#include <gtest/gtest.h>
#include <platform.h>
#include <pkg/package.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <lto_attributes.h>
#include <lto_metadata.h>

#include <codegen/codegen.h>
#include <codegen/genopt.h>
#include <codegen/gensplit.h>
#include <copy_stack_roots.h>
#include <gc_calls.h>
#include <heap_to_stack.h>
#include <native_store_checks.h>
#include <new_object_checks.h>
#include <ponylto_plugin.h>
#include <unswitch_polled_loops.h>

#include "polled_loops.h"
#include "util.h"
#include "trace_holder_util.h"

#include "llvm_config_begin.h"

#include <llvm/IR/GlobalAlias.h>
#include <llvm/IR/InlineAsm.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/InstrTypes.h>
#include <llvm/IR/CFG.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Analysis/AliasAnalysis.h>
#include <llvm/Analysis/CGSCCPassManager.h>
#include <llvm/Analysis/LoopInfo.h>
#include <llvm/Analysis/ValueTracking.h>
#include <llvm/AsmParser/Parser.h>
#include <llvm/Bitcode/BitcodeReader.h>
#include <llvm/Bitcode/BitcodeWriter.h>
#include <llvm/IR/DiagnosticInfo.h>
#include <llvm/IR/DiagnosticPrinter.h>
#include <llvm/IR/Dominators.h>
#include <llvm/IR/Verifier.h>
#include <llvm/IRReader/IRReader.h>
#include <llvm/Linker/Linker.h>
#include <llvm/Object/IRSymtab.h>
#include <llvm/Plugins/PassPlugin.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Target/TargetMachine.h>
#include <llvm/Transforms/IPO/DeadArgumentElimination.h>
#include <llvm/Transforms/IPO/FunctionAttrs.h>
#include <llvm/Transforms/Scalar/SimplifyCFG.h>

#include "llvm_config_end.h"

#define TEST_COMPILE(src) DO(test_compile(src, "ir"))


// The number of calls to `callee` in `fn`.
static size_t count_calls(llvm::Function& fn, llvm::StringRef callee)
{
  size_t count = 0;
  for(auto& block : fn)
  {
    for(auto& inst : block)
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if(call != nullptr && call->getCalledFunction() != nullptr)
        count += call->getCalledFunction()->getName() == callee;
    }
  }
  return count;
}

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
      if(fn.getName().contains("Main$tag_run"))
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

  // Runs attribute inference, so that a callee's parameter gets the
  // attribute that LLVM would infer for it.
  void run_function_attrs()
  {
    run_function_attrs_on(*llvm::unwrap(compile->module));
  }

  static void run_function_attrs_on(llvm::Module& module)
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
    CGPM.addPass(llvm::PostOrderFunctionAttrsPass());

    llvm::ModulePassManager MPM;
    MPM.addPass(
      llvm::createModuleToPostOrderCGSCCPassAdaptor(std::move(CGPM)));
    MPM.run(module, MAM);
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
    EXPECT_FALSE(functions_named(method, "").empty()) << "no " << method;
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
      .getMDKindID(PONY_MD_GC_FRAME);
  }

  static bool calls_poll(llvm::BasicBlock& block)
  {
    for(auto& inst : block)
      if(is_poll(inst))
        return true;
    return false;
  }

  // The blocks of a collecting copy that only run after it makes an ordinary
  // recursive call because not enough of the stack is left.
  static std::set<llvm::BasicBlock*> ordinary_recursion_blocks(
    llvm::Function& fn)
  {
    std::set<llvm::BasicBlock*> blocks;
    llvm::DominatorTree dominators(fn);
    for(auto& block : fn)
    {
      auto* branch = llvm::dyn_cast<llvm::CondBrInst>(block.getTerminator());
      if(branch == nullptr)
        continue;
      auto* check = llvm::dyn_cast<llvm::CallInst>(branch->getCondition());
      if(check == nullptr || check->getCalledFunction() == nullptr ||
        check->getCalledFunction()->getName() != "ponyint_gc_has_stack")
        continue;
      for(auto& other : fn)
        if(dominators.dominates(branch->getSuccessor(1), &other))
          blocks.insert(&other);
    }
    return blocks;
  }

  // The functions that the one collecting tail dispatch for method calls with a
  // jump mark.
  std::vector<std::string> marked_jumps(const char* method)
  {
    std::vector<std::string> marked;
    auto dispatches = functions_named(method, ".gc.tail_dispatch");
    EXPECT_EQ(1u, dispatches.size()) << method;
    for(auto* dispatch : dispatches)
      for(auto& inst : llvm::instructions(*dispatch))
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(call->getAttributes().hasFnAttr(PONY_ATTR_GC_JUMP))
            marked.push_back(call->getCalledOperand()->getName().str());
    return marked;
  }

  // The sorted trace modes of each frame record in the functions that
  // functions_named gives, sorted.
  std::vector<std::vector<uint64_t>> frame_modes(const char* part,
    const char* suffix)
  {
    std::vector<std::vector<uint64_t>> frames;
    auto functions = functions_named(part, suffix);
    EXPECT_FALSE(functions.empty()) << "no " << part;
    for(auto* fn : functions)
      for(auto& inst : llvm::instructions(*fn))
      {
        auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst);
        auto* trace = (store == nullptr) ? nullptr :
          llvm::dyn_cast<llvm::Function>(store->getValueOperand());
        if(trace == nullptr)
          continue;
        std::vector<uint64_t> modes;
        add_trace_modes(*trace, modes);
        std::sort(modes.begin(), modes.end());
        frames.push_back(modes);
      }
    std::sort(frames.begin(), frames.end());
    return frames;
  }

  // Leaves out the polls after ordinary recursive calls in a collecting copy.
  size_t polls_in(const char* part, const char* suffix)
  {
    EXPECT_FALSE(functions_named(part, "").empty()) << "no " << part;
    size_t count = 0;
    for(auto* fn : functions_named(part, suffix))
    {
      auto ordinary = ordinary_recursion_blocks(*fn);
      for(auto& block : *fn)
        if(ordinary.count(&block) == 0)
          for(auto& inst : block)
            if(is_poll(inst))
              count++;
    }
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

  // The number of roots that the polls of the method's only collecting copy
  // pass to a root-tracing helper. It leaves out the poll at its entry and
  // those after ordinary recursive calls.
  //
  // If slot isn't NULL, each root has to come from a stack slot whose name
  // starts with it.
  size_t roots_of_result_polls(const char* method, const char* slot = nullptr)
  {
    auto copies = functions_named(method, ".gc");
    if(copies.size() != 1)
      return 0;
    size_t rooted = 0;
    auto ordinary = ordinary_recursion_blocks(*copies[0]);
    for(auto& block : *copies[0])
    {
      if(block.getSinglePredecessor() == &copies[0]->getEntryBlock() ||
        ordinary.count(&block) != 0)
        continue;
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(call->getCalledFunction() != nullptr &&
            call->getCalledFunction()->getName().starts_with("gc_finish_roots"))
          {
            rooted += call->arg_size() - 1;
            unsigned count = (slot != nullptr) ? call->arg_size() : 0;
            for(unsigned i = 1; i < count; i++)
            {
              // An `asm` call hides the root from the optimizer.
              auto* hidden = llvm::dyn_cast<llvm::CallInst>(
                call->getArgOperand(i));
              EXPECT_TRUE(hidden != nullptr && hidden->isInlineAsm());
              auto* load = (hidden == nullptr) ? nullptr :
                llvm::dyn_cast<llvm::LoadInst>(hidden->getArgOperand(0));
              EXPECT_TRUE(load != nullptr &&
                load->getPointerOperand()->getName().starts_with(slot));
            }
          }
    }
    return rooted;
  }

  // Adds to modes how fn, a helper that traces roots, traces each one.
  static void add_trace_modes(llvm::Function& fn, std::vector<uint64_t>& modes)
  {
    for(auto& inst : llvm::instructions(fn))
    {
      auto* trace = llvm::dyn_cast<llvm::CallBase>(&inst);
      if(trace == nullptr || trace->getCalledFunction() == nullptr ||
        !trace->getCalledFunction()->getName().starts_with("pony_trace"))
        continue;
      auto* mode = llvm::dyn_cast<llvm::ConstantInt>(
        trace->getArgOperand(trace->arg_size() - 1));
      ASSERT_NE(nullptr, mode);
      modes.push_back(mode->getZExtValue());
    }
  }

  // Adds to modes the trace mode of each root that the polls in block pass to a
  // root-tracing helper.
  static void add_root_trace_modes(llvm::BasicBlock& block,
    std::vector<uint64_t>& modes)
  {
    for(auto& inst : block)
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if(call == nullptr || call->getCalledFunction() == nullptr ||
        !call->getCalledFunction()->getName().starts_with("gc_finish_roots"))
        continue;
      DO(add_trace_modes(*call->getCalledFunction(), modes));
    }
  }

  size_t calls_to_copies(llvm::Function* fn, const char* method)
  {
    size_t count = 0;
    for(auto& block : *fn)
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(call->getCalledFunction() != nullptr)
          {
            auto name = call->getCalledFunction()->getName();
            if(name.starts_with(method) && name.ends_with(".gc"))
              count++;
          }
    return count;
  }

  // Code generation can give a value a second name for a while. True if none is
  // left.
  bool names_are_dropped()
  {
    for(auto* fn : functions_named("", ""))
      for(auto& inst : llvm::instructions(*fn))
        if(llvm::isa<llvm::FreezeInst>(inst))
          return false;
    return true;
  }

  // For each call of a collecting copy in the functions whose names contain
  // method and end in suffix, how many roots its frame record has. Needs a
  // debug build.
  std::vector<size_t> roots_of_calls(const char* method,
    const char* suffix = "")
  {
    std::vector<size_t> roots;
    for(auto* fn : functions_named(method, suffix))
      for(auto& block : *fn)
        for(auto& inst : block)
          if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
            if(call->getCalledFunction() != nullptr &&
              call->getCalledFunction()->getName().ends_with(".gc"))
            {
              auto* record = llvm::dyn_cast<llvm::AllocaInst>(
                call->getArgOperand(call->arg_size() - 1));
              // The first two fields are the parent and the trace function.
              roots.push_back(record == nullptr ? 0 :
                record->getAllocatedType()->getStructNumElements() - 2);
            }
    return roots;
  }

  // Which of the program's modules a post-link pipeline receives: the module of
  // the main package's source, or every module linked into one, as full LTO
  // links them.
  enum class Modules { main, all };

  // Writes the optimised modules that `modules` selects to bitcode, reads them
  // back into `context`, which discards value names as lld's LTO context does,
  // and links them into one module. If a read or the link fails, sets `error`
  // to the reason and returns null.
  std::unique_ptr<llvm::Module> link_input(llvm::LLVMContext& context,
    std::string* error, Modules modules = Modules::main)
  {
    context.setDiscardValueNames(true);
    size_t count = modules == Modules::all && compile->per_module_count > 0 ?
      compile->per_module_count : 1;
    std::unique_ptr<llvm::Module> linked;
    for(size_t i = 0; i < count; i++)
    {
      LLVMModuleRef source = compile->per_module_count > 0 ?
        compile->per_module_states[i].module : compile->module;
      std::string bitcode;
      llvm::raw_string_ostream out(bitcode);
      llvm::WriteBitcodeToFile(*llvm::unwrap(source), out);
      out.flush();
      auto read = llvm::parseBitcodeFile(
        llvm::MemoryBufferRef(bitcode, "link_input"), context);
      if(!read)
      {
        *error = llvm::toString(read.takeError());
        return nullptr;
      }
      if(linked == nullptr)
        linked = std::move(*read);
      else if(llvm::Linker::linkModules(*linked, std::move(*read)))
      {
        *error = "the modules don't link";
        return nullptr;
      }
    }
    return linked;
  }

  // Whether a post-link pipeline runs CopyStackRoots.
  enum class RootCopies { made, skipped };

  // Which post-link pipeline runs.
  enum class Lto { full, thin };

  static size_t count_gc_records(llvm::Module& module)
  {
    size_t records = 0;
    for(auto& function : module)
    {
      for(auto& inst : llvm::instructions(function))
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
        records += call != nullptr &&
          call->getAttributes().hasFnAttr(PONY_ATTR_GC_RECORD);
      }
    }
    return records;
  }

  // Runs the post-link pipeline that `lto` selects at O3, for the target of
  // `machine`, with libponylto's passes registered, as lld runs them for a
  // release build, and skips CopyStackRoots when `copies` says so. Sets
  // `unswitched` to whether UnswitchPolledLoops ran, and `late_records` to the
  // number of GC frame records before the last run of OptimizeGcCalls. Verifies
  // the module after each run of OptimizeGcCalls. If it doesn't verify, skips
  // the optional passes that remain, which can crash on invalid IR, and returns
  // false.
  static bool run_post_link(llvm::Module& module, llvm::TargetMachine* machine,
    Lto lto, RootCopies copies, bool* unswitched, size_t* late_records)
  {
    bool valid = true;
    *unswitched = false;
    *late_records = 0;
    llvm::PassInstrumentationCallbacks callbacks;
    callbacks.registerBeforeNonSkippedPassCallback(
      [&](llvm::StringRef pass, llvm::Any)
      {
        if(pass.contains("UnswitchPolledLoops"))
          *unswitched = true;
        if(pass.contains("OptimizeGcCalls"))
          *late_records = count_gc_records(module);
      });
    callbacks.registerShouldRunOptionalPassCallback(
      [&](llvm::StringRef pass, llvm::Any)
      {
        return valid && (copies == RootCopies::made ||
          !pass.contains("CopyStackRoots"));
      });
    callbacks.registerAfterPassCallback(
      [&](llvm::StringRef pass, llvm::Any, const llvm::PreservedAnalyses&)
      {
        if(valid && pass.contains("OptimizeGcCalls"))
          valid = !llvm::verifyModule(module, &llvm::errs());
      });
    llvm::PassBuilder PB(machine, llvm::PipelineTuningOptions(), std::nullopt,
      &callbacks);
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
    llvm::ModulePassManager MPM = lto == Lto::thin ?
      PB.buildThinLTODefaultPipeline(llvm::OptimizationLevel::O3, nullptr) :
      PB.buildLTODefaultPipeline(llvm::OptimizationLevel::O3, nullptr);
    MPM.run(module, MAM);
    return valid;
  }

  // Compiles `src` for a release build and runs the pre-link optimiser. Then
  // runs the full-LTO and then the ThinLTO post-link pipeline, for the target
  // that the compiler uses. Each pipeline gets its own copy of the modules that
  // `modules` selects, linked into one module without value names. Calls
  // `prepare`, if it is set, with the module before the pipeline. Checks that
  // the module verifies before the pipeline, after each run of OptimizeGcCalls
  // and after the pipeline. Then calls `inspect` with the module and the
  // pipeline, after setting `unswitched` and `late_records` as run_post_link
  // does.
  // The ThinLTO pipeline runs on this one module. With only the main module, it
  // models no imports from other modules. With all of them, it models the
  // import of every function.
  void post_link(const char* src,
    const std::function<void(llvm::Module&, Lto)>& inspect,
    RootCopies copies = RootCopies::made, Modules modules = Modules::main,
    const std::function<void(llvm::Module&)>& prepare = nullptr)
  {
    opt.release = true;
    TEST_COMPILE(src);
    DO(optimise());
    auto* machine = reinterpret_cast<llvm::TargetMachine*>(compile->machine);
    ASSERT_NE(nullptr, machine);
    for(Lto lto : {Lto::full, Lto::thin})
    {
      SCOPED_TRACE(lto == Lto::thin ? "ThinLTO" : "full LTO");
      llvm::LLVMContext context;
      std::string error;
      auto module = link_input(context, &error, modules);
      ASSERT_NE(nullptr, module) << error;
      for(auto& fn : *module)
        for(auto& block : fn)
          ASSERT_FALSE(block.hasName()) << fn.getName().str();
      if(prepare != nullptr)
        prepare(*module);
      ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
      ASSERT_TRUE(run_post_link(*module, machine, lto, copies, &unswitched,
        &late_records))
        << "the module doesn't verify after OptimizeGcCalls";
      ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
      inspect(*module, lto);
    }
  }

  // Compiles `src` with the standard builtin package and runs the post-link
  // pipelines on all modules. Then expects that the functions of Main call no
  // realloc function. They must also call no function that the module defines
  // outside Main: the code that can grow the object must be inlined into them,
  // or the realloc check does not see it.
  void expect_no_grow_path(const char* src)
  {
    set_builtin(nullptr);
    auto inspect = [](llvm::Module& module, Lto lto)
    {
      size_t grows = 0;
      size_t main_functions = 0;
      for(auto& function : module)
      {
        if(!function.getName().starts_with("Main$"))
          continue;
        main_functions++;
        for(auto& block : function)
          for(auto& inst : block)
            if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
              if(auto* callee = call->getCalledFunction())
              {
                auto name = callee->getName();
                if(name.contains("realloc"))
                  grows++;
                EXPECT_TRUE(callee->isDeclaration() ||
                  name.starts_with("Main$")) << name.str();
              }
      }
      ASSERT_GT(main_functions, 0u);
      EXPECT_EQ(0u, grows);
    };
    DO(post_link(src, inspect, RootCopies::made, Modules::all));
  }

  // The number of GC frame records before the last run of OptimizeGcCalls in
  // the last post-link pipeline.
  size_t late_records = 0;

  // Whether UnswitchPolledLoops ran in the last post-link pipeline.
  bool unswitched = false;

  // Sets `src` to the files `names`, read from test/midbehavior-gc, and an
  // actor Main that creates the actor `actor`. The midbehavior-gc package
  // declares the modes' FFI functions in main.pony, so `src` declares them too.
  // The modes use Array.init and USize arithmetic, which the test builtin
  // package doesn't have, so this also sets the builtin package to the standard
  // one.
  void midbehavior_mode(const std::vector<const char*>& names,
    const char* actor, std::string* src)
  {
    std::stringstream text;
    for(const char* name : names)
    {
      std::ifstream file(std::string(PONY_SOURCE_DIR) +
        "/test/midbehavior-gc/" + name);
      ASSERT_TRUE(file.is_open()) << name;
      text << file.rdbuf() << "\n";
    }
    *src = "use @pony_exitcode[None](code: I32)\n"
      "use @pony_ctx[Pointer[None]]()\n"
      "use @pony_triggergc[None](ctx: Pointer[None])\n" + text.str() +
      "actor Main\n  new create(env: Env) => " + actor + "\n";
    set_builtin(nullptr);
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

  // Calls to ponyint_gc_native_store in function.
  static size_t count_store_checks(llvm::Function& function)
  {
    size_t count = 0;
    for(auto& block : function)
      for(auto& inst : block)
        if(auto call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if((call->getCalledFunction() != nullptr) &&
            (call->getCalledFunction()->getName() ==
              "ponyint_gc_native_store"))
            count++;

    return count;
  }

  // The one defined function whose name contains part, or nullptr.
  llvm::Function* function_containing(const char* part)
  {
    llvm::Function* found = nullptr;
    for(auto& function : *llvm::unwrap(compile->module))
    {
      if(function.isDeclaration() || !function.getName().contains(part))
        continue;
      if(found != nullptr)
        return nullptr;
      found = &function;
    }

    return found;
  }

  // Compiles a program in which Runner has the given methods, which use the
  // struct Slot, and runs the optimization passes of codegen. A store of a
  // Payload into a Slot's field has a store check. The field is not the first
  // one, so its address is a GEP on the address of the Slot. main is the body
  // of Main's constructor, which must call each method under test. The
  // inliner leaves the function whose name contains not_inlined as a call.
  void compile_slot_methods(const char* methods,
    const char* main = "    Runner.run(Payload, 3)\n",
    const char* not_inlined = nullptr)
  {
    std::string src =
      "class Payload\n"
      "struct Slot\n"
      "  var pad: U64 = 0\n"
      "  var payload: Payload\n"
      "  new create(p: Payload) => payload = p\n"
      "class Runner\n" +
      std::string(methods) +
      "actor Main\n"
      "  new create(env: Env) =>\n" +
      std::string(main);

    opt.release = true;
    TEST_COMPILE(src.c_str());
    if(not_inlined != nullptr)
    {
      auto* function = function_containing(not_inlined);
      ASSERT_NE(nullptr, function) << not_inlined;
      function->addFnAttr(llvm::Attribute::NoInline);
    }
    DO(optimise());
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


// The modules of the compiled program: one per Pony module when codegen
// splits them, otherwise the one module.
static std::vector<llvm::Module*> program_modules(compile_t* c)
{
  std::vector<llvm::Module*> modules;
  if(c->per_module_count == 0)
    modules.push_back(llvm::unwrap(c->module));
  for(size_t i = 0; i < c->per_module_count; i++)
    modules.push_back(llvm::unwrap(c->per_module_states[i].module));
  return modules;
}

static const char* const stamp_src =
  "class C\n"
  "  fun apply(x: U32): U32 => x\n"
  "\n"
  "actor Main\n"
  "  new create(env: Env) =>\n"
  "    C(1)";

// A sanitizer build instruments the runtime bitcode. LLVM inlines it into Pony
// code only if the Pony functions carry the same sanitizer attribute, in every
// module the program is split into. Gives one definition in the first module
// `kind`, stamps, and expects every definition, and no declaration, to have
// `kind` and none to have `other`.
static void expect_stamp_spreads(compile_t* c, llvm::Attribute::AttrKind kind,
  llvm::Attribute::AttrKind other)
{
  auto modules = program_modules(c);
  ASSERT_GT(modules.size(), 1u);

  llvm::Function* instrumented = nullptr;
  for(auto& fn : *modules[0])
  {
    if(!fn.isDeclaration())
    {
      instrumented = &fn;
      break;
    }
  }
  ASSERT_NE(nullptr, instrumented);
  instrumented->addFnAttr(kind);

  codegen_stamp_target_attrs(c);

  size_t definitions = 0;
  size_t declarations = 0;
  for(llvm::Module* module : modules)
  {
    for(auto& fn : *module)
    {
      EXPECT_EQ(!fn.isDeclaration(), fn.hasFnAttribute(kind))
        << fn.getName().str();
      EXPECT_FALSE(fn.hasFnAttribute(other)) << fn.getName().str();
      if(fn.isDeclaration())
        declarations++;
      else
        definitions++;
    }
  }
  EXPECT_GT(definitions, 1u);
  EXPECT_GT(declarations, 0u);
}

TEST_F(CodegenOptimisationTest, StampSpreadsSanitizeThread)
{
  TEST_COMPILE(stamp_src);
  DO(expect_stamp_spreads(compile, llvm::Attribute::SanitizeThread,
    llvm::Attribute::SanitizeAddress));
}

TEST_F(CodegenOptimisationTest, StampSpreadsSanitizeAddress)
{
  TEST_COMPILE(stamp_src);
  DO(expect_stamp_spreads(compile, llvm::Attribute::SanitizeAddress,
    llvm::Attribute::SanitizeThread));
}

// ThinLTO's renameModuleForThinLTO crashes on an unnamed value with local
// linkage. AddressSanitizer's instrumentation adds unnamed private aliases.
TEST(GenSplit, NamesEveryUnnamedLocalValue)
{
  llvm::LLVMContext context;
  llvm::Module module("names", context);
  auto* i8 = llvm::Type::getInt8Ty(context);
  auto* global = new llvm::GlobalVariable(module, i8, true,
    llvm::GlobalValue::PrivateLinkage, llvm::ConstantInt::get(i8, 0));
  auto* function = llvm::Function::Create(
    llvm::FunctionType::get(llvm::Type::getVoidTy(context), false),
    llvm::GlobalValue::InternalLinkage, "", &module);
  llvm::ReturnInst::Create(context,
    llvm::BasicBlock::Create(context, "", function));
  auto* alias = llvm::GlobalAlias::create(i8, 0,
    llvm::GlobalValue::PrivateLinkage, "", global, &module);
  auto* external = new llvm::GlobalVariable(module, i8, true,
    llvm::GlobalValue::ExternalLinkage, llvm::ConstantInt::get(i8, 0),
    "external");

  gensplit_name_local_values(llvm::wrap(&module), 3);

  for(llvm::GlobalValue* value : {(llvm::GlobalValue*)global,
    (llvm::GlobalValue*)function, (llvm::GlobalValue*)alias})
  {
    EXPECT_TRUE(value->hasName());
    EXPECT_TRUE(value->getName().starts_with("__pony_priv.3."))
      << value->getName().str();
    EXPECT_TRUE(value->hasLocalLinkage()) << value->getName().str();
  }
  EXPECT_NE(global->getName(), function->getName());
  EXPECT_NE(function->getName(), alias->getName());
  EXPECT_EQ("external", external->getName());
}

TEST_F(CodegenOptimisationTest, StampAddsNoSanitizerAttributeWhenNoneIsFound)
{
  TEST_COMPILE(stamp_src);
  auto modules = program_modules(compile);
  auto sanitized = [](llvm::Function& fn)
  {
    return fn.hasFnAttribute(llvm::Attribute::SanitizeAddress) ||
      fn.hasFnAttribute(llvm::Attribute::SanitizeThread);
  };
  for(llvm::Module* module : modules)
  {
    for(auto& fn : *module)
    {
      ASSERT_FALSE(sanitized(fn)) << fn.getName().str()
        << " has a sanitizer attribute before the stamp";
    }
  }

  codegen_stamp_target_attrs(compile);

  for(llvm::Module* module : modules)
    for(auto& fn : *module)
      EXPECT_FALSE(sanitized(fn)) << fn.getName().str();
}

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


TEST_F(CodegenOptimisationTest, MergeSendTracedThroughAnyValProducesSendNext)
{
  // In a program that boxes a tuple, a value sent as Any val can be a box, so
  // each send traces it with one call to TraceTop. One call keeps each send in
  // one basic block, so the traced merge still runs.
  const char* src =
    "actor Sink\n"
    "  be take(x: Any val) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    go((\"aa\", U64(1)))\n"
    "  be go(x: Any val) =>\n"
    "    let s = Sink\n"
    "    s.take(x)\n"
    "    s.take(x)\n"
    "    s.take(x)";

  opt.release = true;

  TEST_COMPILE(src);
  DO(optimise());

  ASSERT_GT(count_calls_to("pony_send_next"), (size_t)0);

  // go's __send function traces x once more, as the message to go.
  size_t calls = 0;

  for(auto& fn : *llvm::unwrap(compile->module))
  {
    if(fn.isDeclaration() || !fn.getName().contains("Main$tag_go") ||
      fn.getName().ends_with("__send"))
      continue;

    for(auto& block : fn)
    {
      for(auto& inst : block)
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
        if((call != nullptr) && (call->getCalledFunction() != nullptr) &&
          call->getCalledFunction()->getName().contains("_TraceTop.imm"))
        {
          // The merge needs the call to stay a call.
          EXPECT_TRUE(call->getCalledFunction()->hasFnAttribute(
            llvm::Attribute::NoInline));
          calls++;
        }
      }
    }
  }

  EXPECT_EQ(calls, 3u);
}


TEST_F(CodegenOptimisationTest, SendUnionOfTuplesWithNothingToTrace)
{
  // The union argument, and the union element of the tuple argument, are
  // unboxed into the parameter's tuple before the send. Nothing in those
  // tuples needs tracing, so neither send has a trace round.
  const char* src =
    "primitive P1\n"
    "primitive P2\n"

    "primitive Make\n"
    "  fun apply(): ((U8, P1) | (U8, P2)) => (3, P2)\n"

    "actor Sink\n"
    "  be take(t: (U8, (P1 | P2))) => None\n"
    "  be take_nested(t: (U8, (U8, (P1 | P2)))) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s = Sink\n"
    "    s.take(Make())\n"
    "    s.take_nested((U8(9), Make()))";

  TEST_COMPILE(src);

  size_t sends = 0;
  size_t traces = 0;
  for(auto& function : *llvm::unwrap(compile->module))
  {
    // Main's sender functions (*_send) trace its Env argument; the sends to
    // Sink are in Main's other functions.
    if(!function.getName().starts_with("Main$") ||
      function.getName().ends_with("_send"))
      continue;

    for(auto& block : function)
    {
      for(auto& inst : block)
      {
        auto call = llvm::dyn_cast<llvm::CallBase>(&inst);

        if((call == nullptr) || (call->getCalledFunction() == nullptr))
          continue;

        auto name = call->getCalledFunction()->getName();

        if(name.starts_with("pony_sendv"))
          sends++;
        else if(name == "pony_gc_send")
          traces++;
      }
    }
  }

  // Sink's constructor and the two behaviour calls.
  ASSERT_EQ(sends, (size_t)3);
  ASSERT_EQ(traces, (size_t)0);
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


TEST_F(CodegenOptimisationTest, HeapToStackStructStartingWithAnEmbeddedField)
{
  // A struct that starts with an embedded field is allocated with
  // pony_alloc_small_shared_start, and is promoted like any other allocation.
  const char* src =
    "class C\n"
    "  var x: U64 = 1\n"

    "struct S\n"
    "  embed c: C = C\n"
    "  var y: U64 = 2\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s = S\n"
    "    let x = s.c.x + s.y";

  opt.release = true;

  TEST_COMPILE(src);

  size_t before = count_calls_to("pony_alloc_small_shared_start");
  ASSERT_GT(before, 0u);
  DO(optimise_with_heap_to_stack());
  size_t after = count_calls_to("pony_alloc_small_shared_start");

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

  size_t before = count_heap_allocs_of("U64$Desc");
  DO(run_heap_to_stack());
  size_t after = count_heap_allocs_of("U64$Desc");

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

  size_t before = count_heap_allocs_of("Foo$Desc");
  DO(run_heap_to_stack());
  size_t after = count_heap_allocs_of("Foo$Desc");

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

  size_t before = count_heap_allocs_of("Foo$Desc");
  DO(run_heap_to_stack());
  size_t after = count_heap_allocs_of("Foo$Desc");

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

  size_t before = count_heap_allocs_of("Foo$Desc");
  size_t holders_before = count_heap_allocs_of("Holder$Desc");
  DO(run_heap_to_stack());
  size_t after = count_heap_allocs_of("Foo$Desc");

  ASSERT_LT(count_heap_allocs_of("Holder$Desc"), holders_before);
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

  size_t before = count_heap_allocs_of("Foo$Desc");
  size_t holders_before = count_heap_allocs_of("Holder$Desc");
  DO(run_heap_to_stack());
  size_t after = count_heap_allocs_of("Foo$Desc");

  ASSERT_LT(count_heap_allocs_of("Holder$Desc"), holders_before);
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

  size_t before = count_heap_allocs_of("Foo$Desc");
  size_t holders_before = count_heap_allocs_of("Holder$Desc");
  DO(run_heap_to_stack());
  size_t after = count_heap_allocs_of("Foo$Desc");

  ASSERT_LT(count_heap_allocs_of("Holder$Desc"), holders_before);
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

  size_t before = count_heap_allocs_of("Foo$Desc");
  size_t holders_before = count_heap_allocs_of("Holder$Desc");
  DO(run_heap_to_stack());
  size_t after = count_heap_allocs_of("Foo$Desc");

  ASSERT_LT(count_heap_allocs_of("Holder$Desc"), holders_before);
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

  size_t before = count_heap_allocs_of("Foo$Desc");
  size_t holders_before = count_heap_allocs_of("Holder$Desc");
  DO(run_heap_to_stack());
  size_t after = count_heap_allocs_of("Foo$Desc");

  ASSERT_LT(count_heap_allocs_of("Holder$Desc"), holders_before);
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


TEST_F(CodegenOptimisationTest, HeapToStackTupleArgumentPromoted)
{
  const char* ir =
    "target datalayout = \"e-p:64:64-i64:64\"\n"
    "declare ptr @pony_ctx()\n"
    "declare noalias ptr @pony_alloc_small(ptr, i32)\n"
    "declare void @sink_i64(i64)\n"
    "declare void @ext_nocapture(ptr captures(none))\n"
    "declare i32 @__gxx_personality_v0(...)\n"
    "declare void @gc_finish_roots(ptr, ptr captures(none))"
    " \"pony.gc.finish_roots\"\n"
    "define i64 @read_field({ ptr, i64 } %t) noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  %n = extractvalue { ptr, i64 } %t, 1\n"
    "  %v = load i64, ptr %p\n"
    "  %s = add i64 %v, %n\n"
    "  ret i64 %s\n"
    "}\n"
    "define void @mutate_field({ ptr, i64 } %t) noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  %n = extractvalue { ptr, i64 } %t, 1\n"
    "  store i64 %n, ptr %p\n"
    "  ret void\n"
    "}\n"
    "define ptr @return_loaded({ ptr, i64 } %t) noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  %inner = load ptr, ptr %p\n"
    "  ret ptr %inner\n"
    "}\n"
    "define i64 @read_nested({ { ptr, i64 }, i64 } %t) noinline {\n"
    "  %inner = extractvalue { { ptr, i64 }, i64 } %t, 0\n"
    "  %p = extractvalue { ptr, i64 } %inner, 0\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @hop1({ ptr, i64 } %t) noinline {\n"
    "  %r = call i64 @read_field({ ptr, i64 } %t)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @rec_tuple({ ptr, i64 } %t, i64 %n) noinline {\n"
    "entry:\n"
    "  %done = icmp eq i64 %n, 0\n"
    "  br i1 %done, label %base, label %step\n"
    "base:\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "step:\n"
    "  %n1 = sub i64 %n, 1\n"
    "  %r = call i64 @rec_tuple({ ptr, i64 } %t, i64 %n1)\n"
    "  ret i64 %r\n"
    "}\n"
    "define void @borrow_in_callee({ ptr, i64 } %t) noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  %b = call ptr asm sideeffect \"\", \"=r,0\"(ptr %p)"
    " \"pony.gc.borrow\"\n"
    "  call void @gc_finish_roots(ptr null, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @callee_ext_nocapture({ ptr, i64 } %t) noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  call void @ext_nocapture(ptr %p)\n"
    "  ret void\n"
    "}\n"
    "define i1 @callee_cmp_null_fn({ ptr, i64 } %t) noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  %r = icmp eq ptr %p, null\n"
    "  ret i1 %r\n"
    "}\n"
    "define i64 @callee_invokes_read({ ptr, i64 } %t)"
    " noinline personality ptr @__gxx_personality_v0 {\n"
    "entry:\n"
    "  %r = invoke i64 @read_field({ ptr, i64 } %t)\n"
    "    to label %ok unwind label %err\n"
    "ok:\n"
    "  ret i64 %r\n"
    "err:\n"
    "  %lp = landingpad { ptr, i32 } cleanup\n"
    "  ret i64 0\n"
    "}\n"
    "define i64 @forward_ptr_to_tuple(ptr %p, i64 %n) noinline {\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 %n, 1\n"
    "  %r = call i64 @read_field({ ptr, i64 } %t1)\n"
    "  ret i64 %r\n"
    "}\n"
    "define void @ctor_dup(ptr captures(none) %a, ptr captures(none) %b) {\n"
    "  store i64 1, ptr %a\n"
    "  store i64 2, ptr %b\n"
    "  ret void\n"
    "}\n"
    "define i64 @read_tuple(i64 %n) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %n, ptr %p\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 %n, 1\n"
    "  %r = call i64 @read_field({ ptr, i64 } %t1)\n"
    "  ret i64 %r\n"
    "}\n"
    "define void @mutate_tuple(i64 %n) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 %n, 1\n"
    "  call void @mutate_field({ ptr, i64 } %t1)\n"
    "  ret void\n"
    "}\n"
    "define ptr @return_loaded_field(ptr %x) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %x, ptr %p\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 7, 1\n"
    "  %r = call ptr @return_loaded({ ptr, i64 } %t1)\n"
    "  ret ptr %r\n"
    "}\n"
    "define i64 @nested_tuple(i64 %n) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %n, ptr %p\n"
    "  %i0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %i1 = insertvalue { ptr, i64 } %i0, i64 %n, 1\n"
    "  %o0 = insertvalue { { ptr, i64 }, i64 } undef, { ptr, i64 } %i1, 0\n"
    "  %o1 = insertvalue { { ptr, i64 }, i64 } %o0, i64 1, 1\n"
    "  %r = call i64 @read_nested({ { ptr, i64 }, i64 } %o1)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @multi_hop(i64 %n) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %n, ptr %p\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 %n, 1\n"
    "  %r = call i64 @hop1({ ptr, i64 } %t1)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @recursive_callee(i64 %n) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %n, ptr %p\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 %n, 1\n"
    "  %r = call i64 @rec_tuple({ ptr, i64 } %t1, i64 %n)\n"
    "  ret i64 %r\n"
    "}\n"
    "define void @disjoint_extract(i64 %n) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 %n, 1\n"
    "  %x = extractvalue { ptr, i64 } %t1, 1\n"
    "  call void @sink_i64(i64 %x)\n"
    "  ret void\n"
    "}\n"
    "define { ptr, i64 } @overwrite_insert(i64 %n) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 %n, 1\n"
    "  %t2 = insertvalue { ptr, i64 } %t1, ptr null, 0\n"
    "  ret { ptr, i64 } %t2\n"
    "}\n"
    "define i64 @phi_and_select(i1 %cond, i64 %n) {\n"
    "entry:\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %n, ptr %p\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %ta = insertvalue { ptr, i64 } %t0, i64 1, 1\n"
    "  %tb = insertvalue { ptr, i64 } %t0, i64 2, 1\n"
    "  %ts = select i1 %cond, { ptr, i64 } %ta, { ptr, i64 } %tb\n"
    "  br i1 %cond, label %left, label %right\n"
    "left:\n"
    "  br label %join\n"
    "right:\n"
    "  br label %join\n"
    "join:\n"
    "  %tp = phi { ptr, i64 } [ %ts, %left ], [ %tb, %right ]\n"
    "  %r = call i64 @read_field({ ptr, i64 } %tp)\n"
    "  ret i64 %r\n"
    "}\n"
    "define void @borrow_tuple_arg(i64 %n) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 %n, 1\n"
    "  call void @borrow_in_callee({ ptr, i64 } %t1)\n"
    "  ret void\n"
    "}\n"
    "define i64 @ptr_fallback_via_tuple(i64 %n) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %n, ptr %p\n"
    "  %r = call i64 @forward_ptr_to_tuple(ptr %p, i64 %n)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @normal_tail_call_tuple(i64 %n) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %n, ptr %p\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 %n, 1\n"
    "  %r = tail call i64 @read_field({ ptr, i64 } %t1)\n"
    "  ret i64 %r\n"
    "}\n"
    "define void @dup_newcall_args() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  call void @ctor_dup(ptr %p, ptr %p) \"pony.newcall\"\n"
    "  ret void\n"
    "}\n"
    "define void @ext_nocapture_in_callee(i64 %n) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 %n, 1\n"
    "  call void @callee_ext_nocapture({ ptr, i64 } %t1)\n"
    "  ret void\n"
    "}\n"
    "define i1 @callee_cmp_null(i64 %n) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 %n, 1\n"
    "  %r = call i1 @callee_cmp_null_fn({ ptr, i64 } %t1)\n"
    "  ret i1 %r\n"
    "}\n"
    "define i64 @multi_index_agg(i64 %n) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %n, ptr %p\n"
    "  %a = insertvalue { { ptr, i64 }, i64 } undef, ptr %p, 0, 0\n"
    "  %q = extractvalue { { ptr, i64 }, i64 } %a, 0, 0\n"
    "  %v = load i64, ptr %q\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @invoke_tuple_promoted(i64 %n)"
    " personality ptr @__gxx_personality_v0 {\n"
    "entry:\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %n, ptr %p\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 %n, 1\n"
    "  %r = invoke i64 @read_field({ ptr, i64 } %t1)\n"
    "    to label %ok unwind label %err\n"
    "ok:\n"
    "  ret i64 %r\n"
    "err:\n"
    "  %lp = landingpad { ptr, i32 } cleanup\n"
    "  ret i64 0\n"
    "}\n"
    "define i64 @cached_callee_twice(i64 %n) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %n, ptr %p\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 %n, 1\n"
    "  %r1 = call i64 @read_field({ ptr, i64 } %t1)\n"
    "  %r2 = call i64 @read_field({ ptr, i64 } %t1)\n"
    "  %s = add i64 %r1, %r2\n"
    "  ret i64 %s\n"
    "}\n"
    "define void @tail_finish_roots(ptr %poll) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 42, ptr %p\n"
    "  %b = call ptr asm sideeffect \"\", \"=r,0\"(ptr %p)"
    " \"pony.gc.borrow\"\n"
    "  tail call void @gc_finish_roots(ptr %poll, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define i64 @callee_invoke_promoted(i64 %n) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %n, ptr %p\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 %n, 1\n"
    "  %r = call i64 @callee_invokes_read({ ptr, i64 } %t1)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i1 @zero_gep_cmp_null() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %q = getelementptr i8, ptr %p, i64 0\n"
    "  %r = icmp eq ptr %q, null\n"
    "  ret i1 %r\n"
    "}\n";

  llvm::LLVMContext context;
  llvm::SMDiagnostic err;
  auto module = llvm::parseAssemblyString(ir, err, context);
  ASSERT_NE(nullptr, module.get()) << err.getMessage().str();

  run_heap_to_stack_on(*module);

  const char* promoted[] = {
    "read_tuple", "mutate_tuple", "return_loaded_field", "nested_tuple",
    "multi_hop", "recursive_callee", "disjoint_extract", "overwrite_insert",
    "phi_and_select", "borrow_tuple_arg", "ptr_fallback_via_tuple",
    "normal_tail_call_tuple", "dup_newcall_args", "ext_nocapture_in_callee",
    "callee_cmp_null", "multi_index_agg", "invoke_tuple_promoted",
    "cached_callee_twice", "tail_finish_roots", "callee_invoke_promoted",
    "zero_gep_cmp_null"
  };

  for(const char* name : promoted)
  {
    llvm::Function* fn = module->getFunction(name);
    ASSERT_NE(nullptr, fn) << name;
    EXPECT_EQ((size_t)0, count_alloc_calls(*fn)) << name;
  }

  // Verify the tail flag was cleared on normal_tail_call_tuple.
  llvm::Function* tail_fn = module->getFunction("normal_tail_call_tuple");
  ASSERT_NE(nullptr, tail_fn);
  bool found_call = false;
  for(auto& bb : *tail_fn)
  {
    for(auto& inst : bb)
    {
      if(auto* ci = llvm::dyn_cast<llvm::CallInst>(&inst))
      {
        if((ci->getCalledFunction() != nullptr) &&
          (ci->getCalledFunction()->getName() == "read_field"))
        {
          found_call = true;
          EXPECT_FALSE(ci->isTailCall());
        }
      }
    }
  }
  EXPECT_TRUE(found_call);

  // Verify @ctor_dup was inlined cleanly once in dup_newcall_args.
  llvm::Function* dup_fn = module->getFunction("dup_newcall_args");
  ASSERT_NE(nullptr, dup_fn);
  for(auto& bb : *dup_fn)
  {
    for(auto& inst : bb)
    {
      if(auto* cb = llvm::dyn_cast<llvm::CallBase>(&inst))
      {
        if(cb->getCalledFunction() != nullptr)
          EXPECT_NE("ctor_dup", cb->getCalledFunction()->getName());
      }
    }
  }

  // Verify tail flag was cleared on gc_finish_roots in tail_finish_roots.
  llvm::Function* fin_fn = module->getFunction("tail_finish_roots");
  ASSERT_NE(nullptr, fin_fn);
  bool found_finish = false;
  for(auto& bb : *fin_fn)
  {
    for(auto& inst : bb)
    {
      if(auto* ci = llvm::dyn_cast<llvm::CallInst>(&inst))
      {
        if((ci->getCalledFunction() != nullptr) &&
          (ci->getCalledFunction()->getName() == "gc_finish_roots"))
        {
          found_finish = true;
          EXPECT_FALSE(ci->isTailCall());
        }
      }
    }
  }
  EXPECT_TRUE(found_finish);
}


TEST_F(CodegenOptimisationTest, HeapToStackRecursiveConstructors)
{
  // Each constructor creates objects and keeps none of them, so each copy of a
  // constructor that the pass inlines can bring more objects to move.
  auto constructor = [](const std::string& name,
    std::initializer_list<const char*> created)
  {
    std::string ir = "define void @" + name + "(ptr %this, i64 %n) {\n"
      "  store i64 %n, ptr %this\n"
      "  %more = icmp ugt i64 %n, 1\n"
      "  br i1 %more, label %then, label %done\n"
      "then:\n"
      "  %ctx = call ptr @pony_ctx()\n"
      "  %m = sub i64 %n, 1\n";
    size_t count = 0;

    for(const char* other : created)
    {
      std::string object = "%object" + std::to_string(count++);
      ir += "  " + object + " = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
        "  call void @" + other + "(ptr " + object + ", i64 %m) "
          "\"pony.newcall\"\n";
    }

    return ir +
      "  br label %done\n"
      "done:\n"
      "  ret void\n"
      "}\n";
  };

  const std::string programs[] =
  {
    constructor("a", {"a", "a", "a", "a", "a", "a", "a", "a"}),
    constructor("a", {"b", "b", "c", "c"}) +
      constructor("b", {"a", "a", "c", "c"}) +
      constructor("c", {"a", "a", "b", "b"})
  };

  for(const std::string& program : programs)
  {
    std::string ir =
      "declare ptr @pony_ctx()\n"
      "declare ptr @pony_alloc_small(ptr, i32)\n" + program;
    SCOPED_TRACE(ir);
    llvm::LLVMContext context;
    llvm::SMDiagnostic err;
    auto module = llvm::parseAssemblyString(ir, err, context);
    ASSERT_NE(nullptr, module.get()) << err.getMessage().str();

    run_heap_to_stack_on(*module);
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

    for(llvm::Function& ctor : *module)
    {
      if(ctor.isDeclaration())
        continue;

      EXPECT_EQ(0u, count_alloc_calls(ctor));
      EXPECT_GT(100000u, ctor.getInstructionCount());
    }
  }
}

TEST_F(CodegenOptimisationTest, HeapToStackInlinesAWideRecursiveConstructor)
{
  // The argument of each inner constructor call is 0, which removes most of its
  // copy. Only what is left counts against the limit, so all the copies fit.
  std::string ir =
    "declare ptr @pony_ctx()\n"
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "define void @ctor(ptr %this, i64 %n) {\n"
    "  %ctx = call ptr @pony_ctx()\n"
    "  %last = icmp eq i64 %n, 0\n"
    "  %m = sub i64 %n, 1\n"
    "  br label %field0\n";

  const size_t fields = 32;

  for(size_t i = 0; i < fields; i++)
  {
    std::string n = std::to_string(i);
    std::string next = std::to_string(i + 1);
    ir += "field" + n + ":\n"
      "  br i1 %last, label %none" + n + ", label %more" + n + "\n"
      "more" + n + ":\n"
      "  %object" + n + " = call ptr @pony_alloc_small(ptr %ctx, i32 3)\n"
      "  call void @ctor(ptr %object" + n + ", i64 %m) \"pony.newcall\"\n"
      "  br label %none" + n + "\n"
      "none" + n + ":\n"
      "  %value" + n + " = phi ptr [ null, %field" + n + " ], "
        "[ %object" + n + ", %more" + n + " ]\n"
      "  %slot" + n + " = getelementptr ptr, ptr %this, i64 " + n + "\n"
      "  store ptr %value" + n + ", ptr %slot" + n + "\n"
      "  br label %field" + next + "\n";
  }

  ir += "field" + std::to_string(fields) + ":\n"
    "  ret void\n"
    "}\n"
    "define void @caller() {\n"
    "  %ctx = call ptr @pony_ctx()\n"
    "  %object = call ptr @pony_alloc_small(ptr %ctx, i32 3)\n"
    "  call void @ctor(ptr %object, i64 1) \"pony.newcall\"\n"
    "  ret void\n"
    "}\n";

  llvm::LLVMContext context;
  llvm::SMDiagnostic err;
  auto module = llvm::parseAssemblyString(ir, err, context);
  ASSERT_NE(nullptr, module.get()) << err.getMessage().str();

  run_heap_to_stack_on(*module);
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  llvm::Function* caller = module->getFunction("caller");
  EXPECT_EQ(0u, count_alloc_calls(*caller));
  EXPECT_EQ(0u, count_calls(*caller, "ctor"));
}

TEST_F(CodegenOptimisationTest, HeapToStackInlinesAConstructorIntoItself)
{
  // The pass runs on @ctor first and moves %dropped to the stack there. So in
  // @caller, %dropped is no longer an allocation, and the pass doesn't inline
  // its constructor call. @caller has no constructor call left only if the pass
  // already inlined @ctor into itself.
  const char* ir =
    "declare ptr @pony_ctx()\n"
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "define void @ctor(ptr %this, i64 %n) {\n"
    "  %ctx = call ptr @pony_ctx()\n"
    "  %kept = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store ptr %kept, ptr %this\n"
    "  %more = icmp ugt i64 %n, 0\n"
    "  br i1 %more, label %then, label %done\n"
    "then:\n"
    "  %dropped = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  %m = sub i64 %n, 1\n"
    "  call void @ctor(ptr %dropped, i64 %m) \"pony.newcall\"\n"
    "  br label %done\n"
    "done:\n"
    "  ret void\n"
    "}\n"
    "define void @caller() {\n"
    "  %ctx = call ptr @pony_ctx()\n"
    "  %a = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @ctor(ptr %a, i64 1) \"pony.newcall\"\n"
    "  ret void\n"
    "}\n";

  llvm::LLVMContext context;
  llvm::SMDiagnostic err;
  auto module = llvm::parseAssemblyString(ir, err, context);
  ASSERT_NE(nullptr, module.get()) << err.getMessage().str();

  run_heap_to_stack_on(*module);
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  llvm::Function* caller = module->getFunction("caller");
  EXPECT_EQ(0u, count_alloc_calls(*caller));
  EXPECT_EQ(0u, count_calls(*caller, "ctor"));
}

TEST_F(CodegenOptimisationTest, MarksAConstructorCallForANewObject)
{
  const char* src =
    "class C\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) => C\n";
  TEST_COMPILE(src);
  auto constructors = functions_named("C$ref_create_", "");
  ASSERT_EQ(1u, constructors.size());
  size_t calls = 0;
  for(auto* user : constructors[0]->users())
    if(auto* call = llvm::dyn_cast<llvm::CallBase>(user))
    {
      EXPECT_TRUE(call->getAttributes().hasFnAttr(PONY_ATTR_NEWCALL));
      calls++;
    }
  EXPECT_LT(0u, calls);
}

TEST_F(CodegenOptimisationTest, HeapToStackInlinesAConstructorThatLLVMMerged)
{
  // Without the calls of @one and @two, LLVM also merges the allocations. With
  // them, the merged constructor call gets one of two objects.
  for(size_t objects : {1, 2})
  {
    SCOPED_TRACE(objects);
    bool two = objects == 2;
    std::string ir = std::string(
      "declare ptr @pony_ctx()\n"
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare void @one()\n"
      "declare void @two()\n"
      "define void @ctor(ptr %this, i64 %n) noinline {\n"
      "  store i64 %n, ptr %this\n"
      "  ret void\n"
      "}\n"
      "define i64 @f(i1 %c) {\n"
      "  %ctx = call ptr @pony_ctx()\n"
      "  br i1 %c, label %then, label %else\n"
      "then:\n") + (two ? "  call void @one()\n" : "") +
      "  %a = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n" +
      (two ? "  call void @two()\n" : "") +
      "  call void @ctor(ptr %a, i64 1) \"" PONY_ATTR_NEWCALL "\"\n"
      "  br label %join\n"
      "else:\n" + (two ? "  call void @two()\n" : "") +
      "  %b = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n" +
      (two ? "  call void @one()\n" : "") +
      "  call void @ctor(ptr %b, i64 " + (two ? "1" : "2") +
        ") \"" PONY_ATTR_NEWCALL "\"\n"
      "  br label %join\n"
      "join:\n"
      "  %p = phi ptr [ %a, %then ], [ %b, %else ]\n"
      "  %r = load i64, ptr %p\n"
      "  ret i64 %r\n"
      "}\n";
    llvm::LLVMContext context;
    llvm::SMDiagnostic err;
    auto module = llvm::parseAssemblyString(ir, err, context);
    ASSERT_NE(nullptr, module.get()) << err.getMessage().str();
    llvm::Function* fn = module->getFunction("f");
    llvm::Function* ctor = module->getFunction("ctor");

    llvm::PassBuilder builder;
    llvm::LoopAnalysisManager loops;
    llvm::FunctionAnalysisManager functions;
    llvm::CGSCCAnalysisManager sccs;
    llvm::ModuleAnalysisManager modules;
    builder.registerModuleAnalyses(modules);
    builder.registerCGSCCAnalyses(sccs);
    builder.registerFunctionAnalyses(functions);
    builder.registerLoopAnalyses(loops);
    builder.crossRegisterProxies(loops, functions, sccs, modules);
    llvm::SimplifyCFGPass(llvm::SimplifyCFGOptions().hoistCommonInsts(true)
      .sinkCommonInsts(true)).run(*fn, functions);
    ASSERT_EQ(objects, count_alloc_calls(*fn));
    ASSERT_EQ(1u, ctor->getNumUses());

    run_heap_to_stack_on(*module);
    EXPECT_EQ(0u, count_alloc_calls(*fn));
    EXPECT_TRUE(ctor->use_empty());
  }
}

TEST_F(CodegenOptimisationTest, HeapToStackInlinesAConstructorThatLostAnArg)
{
  const char* ir =
    "declare ptr @pony_ctx()\n"
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "define internal void @ctor(ptr %this, i64 %n, i64 %unused) noinline {\n"
    "  store i64 %n, ptr %this\n"
    "  ret void\n"
    "}\n"
    "define i64 @f(i64 %n) {\n"
    "  %ctx = call ptr @pony_ctx()\n"
    "  %a = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @ctor(ptr %a, i64 %n, i64 1) \"" PONY_ATTR_NEWCALL "\"\n"
    "  %r = load i64, ptr %a\n"
    "  ret i64 %r\n"
    "}\n";
  llvm::LLVMContext context;
  llvm::SMDiagnostic err;
  auto module = llvm::parseAssemblyString(ir, err, context);
  ASSERT_NE(nullptr, module.get()) << err.getMessage().str();
  llvm::ModuleAnalysisManager modules;
  llvm::DeadArgumentEliminationPass().run(*module, modules);
  llvm::Function* ctor = module->getFunction("ctor");
  ASSERT_EQ(2u, ctor->arg_size());

  run_heap_to_stack_on(*module);
  EXPECT_EQ(0u, count_alloc_calls(*module->getFunction("f")));
  ctor = module->getFunction("ctor");
  EXPECT_TRUE((ctor == nullptr) || ctor->use_empty());
}

TEST_F(CodegenOptimisationTest, HeapToStackTupleAllocaSlot)
{
  std::string ir =
    "target datalayout = \"e-p:64:64-i64:64-i128:128\"\n"
    "@g = global ptr null\n"
    "declare ptr @pony_ctx()\n"
    "declare noalias ptr @pony_alloc_small(ptr, i32)\n"
    "declare void @llvm.lifetime.start.p0(ptr)\n"
    "declare void @llvm.lifetime.end.p0(ptr)\n"
    "declare void @llvm.memcpy.p0.p0.i64(ptr, ptr, i64, i1)\n"
    "declare void @sink_i64(i64)\n"
    "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
    "declare ptr @ponyint_gc_begin_mark(ptr, ptr)\n"
    "declare void @gc_finish_roots(ptr, ptr captures(none))"
    " \"pony.gc.finish_roots\"\n"
    "declare void @collect.gc(ptr) \"pony.gc.collecting\"\n"
    "declare void @collect_two.gc(ptr, ptr) \"pony.gc.collecting\"\n"
    "declare void @collect_poll(ptr) \"pony.gc.needs_poll\"\n"
    "declare void @collect_frame_md(ptr)\n"
    "declare void @escape_non_gc(ptr)\n"
    "declare void @escape.gc(ptr)\n";
  ir +=
    "define i64 @read_field({ ptr, i64 } %t) noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @callee_slot_helper({ ptr, i64 } %t) noinline {\n"
    "  %slot = alloca { ptr, i64 }, align 8\n"
    "  call void @llvm.lifetime.start.p0(ptr %slot)\n"
    "  store { ptr, i64 } %t, ptr %slot\n"
    "  %p = load ptr, ptr %slot\n"
    "  %v = load i64, ptr %p\n"
    "  call void @llvm.lifetime.end.p0(ptr %slot)\n"
    "  ret i64 %v\n"
    "}\n"
    "define void @callee_self_store_helper({ ptr, i64 } %t) noinline {\n"
    "  %slot = alloca { ptr, i64 }, align 8\n"
    "  store { ptr, i64 } %t, ptr %slot\n"
    "  store ptr %slot, ptr %slot\n"
    "  ret void\n"
    "}\n"
    "define void @callee_reload_escape_helper({ ptr, i64 } %t) noinline {\n"
    "  %slot = alloca { ptr, i64 }, align 8\n"
    "  store { ptr, i64 } %t, ptr %slot\n"
    "  %p = load ptr, ptr %slot\n"
    "  store ptr %p, ptr @g\n"
    "  ret void\n"
    "}\n"
    "define i64 @callee_nonconst_gep_helper({ ptr, i64 } %t, i64 %idx)"
    " noinline {\n"
    "  %slot = alloca [2 x { ptr, i64 }], align 8\n"
    "  store { ptr, i64 } %t, ptr %slot\n"
    "  %gep = getelementptr [2 x { ptr, i64 }], ptr %slot, i64 0, i64 %idx\n"
    "  %re = load { ptr, i64 }, ptr %gep\n"
    "  %p = extractvalue { ptr, i64 } %re, 0\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @caller_slot_reload_field(i64 %n) {\n"
    "  %slot = alloca { i64, ptr }, align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %n, ptr %p\n"
    "  %t0 = insertvalue { i64, ptr } undef, i64 %n, 0\n"
    "  %t1 = insertvalue { i64, ptr } %t0, ptr %p, 1\n"
    "  store { i64, ptr } %t1, ptr %slot\n"
    "  %f1 = getelementptr inbounds { i64, ptr }, ptr %slot, i32 0, i32 1\n"
    "  %p2 = load ptr, ptr %f1\n"
    "  %v = load i64, ptr %p2\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @caller_slot_reload_whole(i64 %n) {\n"
    "  %slot = alloca { ptr, i64 }, align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %n, ptr %p\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 %n, 1\n"
    "  store { ptr, i64 } %t1, ptr %slot\n"
    "  %re = load { ptr, i64 }, ptr %slot\n"
    "  %r = call i64 @read_field({ ptr, i64 } %re)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @callee_slot_reload(i64 %n) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %n, ptr %p\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 %n, 1\n"
    "  %r = call i64 @callee_slot_helper({ ptr, i64 } %t1)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @loop_overwrite_nonzero_offset(i64 %n) {\n"
    "entry:\n"
    "  %slot = alloca { i64, ptr }, align 8\n"
    "  br label %loop\n"
    "loop:\n"
    "  %i = phi i64 [ 0, %entry ], [ %i1, %loop ]\n"
    "  %acc = phi i64 [ 0, %entry ], [ %acc1, %loop ]\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %i, ptr %p\n"
    "  %t0 = insertvalue { i64, ptr } undef, i64 %i, 0\n"
    "  %t1 = insertvalue { i64, ptr } %t0, ptr %p, 1\n"
    "  store { i64, ptr } %t1, ptr %slot\n"
    "  %f1 = getelementptr inbounds { i64, ptr }, ptr %slot, i32 0, i32 1\n"
    "  %p2 = load ptr, ptr %f1\n"
    "  %v = load i64, ptr %p2\n"
    "  %acc1 = add i64 %acc, %v\n"
    "  %i1 = add i64 %i, 1\n"
    "  %done = icmp eq i64 %i1, %n\n"
    "  br i1 %done, label %exit, label %loop\n"
    "exit:\n"
    "  ret i64 %acc1\n"
    "}\n"
    "define i64 @loop_padding_not_overwrite(i64 %n, i1 %cond) {\n"
    "entry:\n"
    "  %slot = alloca { i8, i128 }, align 16\n"
    "  br label %loop\n"
    "loop:\n"
    "  %i = phi i64 [ 0, %entry ], [ %i1, %cont ]\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %i, ptr %p\n"
    "  br i1 %cond, label %do_store, label %do_pad\n"
    "do_store:\n"
    "  %off8 = getelementptr i8, ptr %slot, i64 8\n"
    "  store ptr %p, ptr %off8\n"
    "  br label %cont\n"
    "do_pad:\n"
    "  store { i8, i128 } zeroinitializer, ptr %slot\n"
    "  %off8b = getelementptr i8, ptr %slot, i64 8\n"
    "  %prev = load ptr, ptr %off8b\n"
    "  %v = load i64, ptr %prev\n"
    "  call void @sink_i64(i64 %v)\n"
    "  br label %cont\n"
    "cont:\n"
    "  %i1 = add i64 %i, 1\n"
    "  %done = icmp eq i64 %i1, %n\n"
    "  br i1 %done, label %exit, label %loop\n"
    "exit:\n"
    "  ret i64 %i1\n"
    "}\n"
    "define void @type_pun_load(i64 %n) {\n"
    "  %slot = alloca { ptr, i64 }, align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 %n, 1\n"
    "  store { ptr, i64 } %t1, ptr %slot\n"
    "  %raw = load i64, ptr %slot\n"
    "  call void @sink_i64(i64 %raw)\n"
    "  ret void\n"
    "}\n"
    "define void @nested_padding_load() {\n"
    "  %slot = alloca { { i8 }, i64 }, align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %off4 = getelementptr i8, ptr %slot, i64 4\n"
    "  store ptr %p, ptr %off4\n"
    "  %re = load { { i8 }, i64 }, ptr %slot\n"
    "  %x = extractvalue { { i8 }, i64 } %re, 1\n"
    "  call void @sink_i64(i64 %x)\n"
    "  ret void\n"
    "}\n";
  ir +=
    "define void @partial_overlap_load() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %off4 = getelementptr i8, ptr %slot, i64 4\n"
    "  %v = load i64, ptr %off4\n"
    "  call void @sink_i64(i64 %v)\n"
    "  ret void\n"
    "}\n"
    "define i64 @nonconst_gep_tuple_caller(i64 %idx) {\n"
    "  %slot = alloca [2 x { ptr, i64 }], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 1, ptr %p\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 1, 1\n"
    "  store { ptr, i64 } %t1, ptr %slot\n"
    "  %gep = getelementptr [2 x { ptr, i64 }], ptr %slot, i64 0, i64 %idx\n"
    "  %re = load { ptr, i64 }, ptr %gep\n"
    "  %q = extractvalue { ptr, i64 } %re, 0\n"
    "  %v = load i64, ptr %q\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @nonconst_gep_tuple_callee(i64 %idx) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 1, 1\n"
    "  %r = call i64 @callee_nonconst_gep_helper({ ptr, i64 } %t1, i64 %idx)\n"
    "  ret i64 %r\n"
    "}\n"
    "define void @callee_alloca_self_store() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 1, 1\n"
    "  call void @callee_self_store_helper({ ptr, i64 } %t1)\n"
    "  ret void\n"
    "}\n"
    "define void @callee_alloca_reload_escape() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 1, 1\n"
    "  call void @callee_reload_escape_helper({ ptr, i64 } %t1)\n"
    "  ret void\n"
    "}\n"
    "define void @slot_borrow_loaded_no_lifetime() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot)"
    " \"pony.gc.borrow\"\n"
    "  %re = load ptr, ptr %root\n"
    "  store ptr %re, ptr @g\n"
    "  ret void\n"
    "}\n"
    "define void @slot_borrow_gc_frame() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %frame = alloca [24 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot)"
    " \"pony.gc.borrow\"\n"
    "  %fslot = getelementptr i8, ptr %frame, i64 16\n"
    "  store ptr %root, ptr %fslot\n"
    "  %rec = call ptr asm \"\", \"=r,0\"(ptr %frame) \""
    PONY_ATTR_GC_RECORD "\"\n"
    "  call void @collect.gc(ptr %rec)\n"
    "  ret void\n"
    "}\n"
    "define i64 @disjoint_tuple_slot_load(i64 %n) {\n"
    "  %slot = alloca { ptr, i64 }, align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 %n, 1\n"
    "  store { ptr, i64 } %t1, ptr %slot\n"
    "  %f1 = getelementptr inbounds { ptr, i64 }, ptr %slot, i32 0, i32 1\n"
    "  %v = load i64, ptr %f1\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @struct_multifield_overwrite(i64 %n, i1 %cond) {\n"
    "entry:\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  br label %loop\n"
    "loop:\n"
    "  %i = phi i64 [ 0, %entry ], [ %i1, %cont ]\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %i, ptr %p\n"
    "  br i1 %cond, label %do_store, label %do_over\n"
    "do_store:\n"
    "  store ptr %p, ptr %slot\n"
    "  br label %cont\n"
    "do_over:\n"
    "  store { i32, i32 } zeroinitializer, ptr %slot\n"
    "  %re = load ptr, ptr %slot\n"
    "  %v = load i64, ptr %re\n"
    "  call void @sink_i64(i64 %v)\n"
    "  br label %cont\n"
    "cont:\n"
    "  %i1 = add i64 %i, 1\n"
    "  %done = icmp eq i64 %i1, %n\n"
    "  br i1 %done, label %exit, label %loop\n"
    "exit:\n"
    "  ret i64 %i1\n"
    "}\n"
    "define i64 @struct_tail_padding_not_overwrite(i64 %n, i1 %cond) {\n"
    "entry:\n"
    "  %slot = alloca { i64, i8 }, align 8\n"
    "  br label %loop\n"
    "loop:\n"
    "  %i = phi i64 [ 0, %entry ], [ %i1, %cont ]\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %i, ptr %p\n"
    "  br i1 %cond, label %do_store, label %do_pad\n"
    "do_store:\n"
    "  %off8 = getelementptr i8, ptr %slot, i64 8\n"
    "  store ptr %p, ptr %off8\n"
    "  br label %cont\n"
    "do_pad:\n"
    "  store { i64, i8 } zeroinitializer, ptr %slot\n"
    "  %off8b = getelementptr i8, ptr %slot, i64 8\n"
    "  %prev = load ptr, ptr %off8b\n"
    "  %v = load i64, ptr %prev\n"
    "  call void @sink_i64(i64 %v)\n"
    "  br label %cont\n"
    "cont:\n"
    "  %i1 = add i64 %i, 1\n"
    "  %done = icmp eq i64 %i1, %n\n"
    "  br i1 %done, label %exit, label %loop\n"
    "exit:\n"
    "  ret i64 %i1\n"
    "}\n"
    "define i1 @misaligned_dyn_load_leaks_addr(i64 %idx) {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %g = getelementptr i8, ptr %slot, i64 %idx\n"
    "  %v = load ptr, ptr %g, align 1\n"
    "  %r = icmp eq ptr %v, null\n"
    "  ret i1 %r\n"
    "}\n"
    "define void @slot_lifetime_operand_bundle() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %other = alloca [16 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  call void @llvm.lifetime.start.p0(ptr %other) [ \"deopt\"(ptr %slot) ]\n"
    "  ret void\n"
    "}\n"
    "define void @slot_memcpy_dest() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %other = alloca [16 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  call void @llvm.memcpy.p0.p0.i64(ptr %slot, ptr %other, i64 16,"
    " i1 false)\n"
    "  ret void\n"
    "}\n"
    "define void @slot_borrow_gc_frame_md() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %frame = alloca [24 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot)"
    " \"pony.gc.borrow\"\n"
    "  %fslot = getelementptr i8, ptr %frame, i64 16\n"
    "  store ptr %root, ptr %fslot\n"
    "  call void @collect_frame_md(ptr %frame), !pony.gc.frame !0\n"
    "  ret void\n"
    "}\n"
    "define void @slot_borrow_gc_needs_poll() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %frame = alloca [24 x i8], align 8\n"
    "  call void @llvm.lifetime.start.p0(ptr %frame)\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot)"
    " \"pony.gc.borrow\"\n"
    "  store ptr %root, ptr %frame\n"
    "  call void @collect_poll(ptr %frame)\n"
    "  call void @llvm.lifetime.end.p0(ptr %frame)\n"
    "  ret void\n"
    "}\n"
    "define void @slot_borrow_inlined_poll() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %frame = alloca [24 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot)"
    " \"pony.gc.borrow\"\n"
    "  store ptr %root, ptr %frame\n"
    "  %poll = call ptr @ponyint_gc_poll(ptr %c, ptr %frame, ptr null)\n"
    "  ret void\n"
    "}\n"
    "define void @slot_borrow_chained_gc_frame() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %outer = alloca [24 x i8], align 8\n"
    "  %inner = alloca [24 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot)"
    " \"pony.gc.borrow\"\n"
    "  store ptr %root, ptr %outer\n"
    "  store ptr %outer, ptr %inner\n"
    "  %poll = call ptr @ponyint_gc_poll(ptr %c, ptr %inner, ptr null)\n"
    "  ret void\n"
    "}\n"
    "define void @slot_borrow_begins_collection() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %frame = alloca [24 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot)"
    " \"pony.gc.borrow\"\n"
    "  store ptr %root, ptr %frame\n"
    "  %poll = call ptr @ponyint_gc_begin_mark(ptr %c, ptr %frame)\n"
    "  call void @gc_finish_roots(ptr %poll, ptr null)\n"
    "  ret void\n"
    "}\n"
    "define void @slot_borrow_begins_collection_phi(i1 %due) {\n"
    "entry:\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %frame = alloca [24 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot)"
    " \"pony.gc.borrow\"\n"
    "  store ptr %root, ptr %frame\n"
    "  br i1 %due, label %mark, label %join\n"
    "mark:\n"
    "  %begun = call ptr @ponyint_gc_begin_mark(ptr %c, ptr %frame)\n"
    "  br label %join\n"
    "join:\n"
    "  %poll = phi ptr [ %begun, %mark ], [ null, %entry ]\n"
    "  call void @gc_finish_roots(ptr %poll, ptr null)\n"
    "  ret void\n"
    "}\n"
    "define void @slot_borrow_tail_collecting() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %frame = alloca [24 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot)"
    " \"pony.gc.borrow\"\n"
    "  store ptr %root, ptr %frame\n"
    "  %rec = call ptr asm \"\", \"=r,0\"(ptr %frame) \""
    PONY_ATTR_GC_RECORD "\"\n"
    "  tail call void @collect.gc(ptr %rec)\n"
    "  ret void\n"
    "}\n";
  ir +=
    "define void @slot_borrow_musttail_collecting(ptr %unused) {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %frame = alloca [24 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot)"
    " \"pony.gc.borrow\"\n"
    "  store ptr %root, ptr %frame\n"
    "  %rec = call ptr asm \"\", \"=r,0\"(ptr %frame) \""
    PONY_ATTR_GC_RECORD "\"\n"
    "  musttail call void @collect.gc(ptr %rec)\n"
    "  ret void\n"
    "}\n"
    "define void @slot_borrow_chained_gc_frame_escapes() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %outer = alloca [24 x i8], align 8\n"
    "  %inner = alloca [24 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot)"
    " \"pony.gc.borrow\"\n"
    "  store ptr %root, ptr %outer\n"
    "  store ptr %outer, ptr %inner\n"
    "  call void @escape_non_gc(ptr %inner)\n"
    "  ret void\n"
    "}\n"
    "define void @slot_borrow_frame_loaded() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %frame = alloca [24 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot)"
    " \"pony.gc.borrow\"\n"
    "  store ptr %root, ptr %frame\n"
    "  %re = load ptr, ptr %frame\n"
    "  store ptr %re, ptr @g\n"
    "  ret void\n"
    "}\n"
    "define void @slot_borrow_frame_non_gc_call() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %frame = alloca [24 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot)"
    " \"pony.gc.borrow\"\n"
    "  store ptr %root, ptr %frame\n"
    "  call void @escape_non_gc(ptr %frame)\n"
    "  ret void\n"
    "}\n"
    "define void @slot_borrow_frame_non_generated_gc() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %frame = alloca [24 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot)"
    " \"pony.gc.borrow\"\n"
    "  store ptr %root, ptr %frame\n"
    "  call void @escape.gc(ptr %frame)\n"
    "  ret void\n"
    "}\n"
    "define void @slot_borrow_frame_wrong_arg_pos() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %frame = alloca [24 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot)"
    " \"pony.gc.borrow\"\n"
    "  store ptr %root, ptr %frame\n"
    "  call void @collect_two.gc(ptr %frame, ptr null)\n"
    "  ret void\n"
    "}\n"
    "define void @slot_borrow_frame_addr_stored() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %frame = alloca [24 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot)"
    " \"pony.gc.borrow\"\n"
    "  store ptr %root, ptr %frame\n"
    "  store ptr %frame, ptr @g\n"
    "  ret void\n"
    "}\n"
    "define void @slot_borrow_sideeffect_record() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %frame = alloca [24 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot)"
    " \"pony.gc.borrow\"\n"
    "  store ptr %root, ptr %frame\n"
    "  %rec = call ptr asm sideeffect \"\", \"=r,0\"(ptr %frame) \""
    PONY_ATTR_GC_RECORD "\"\n"
    "  call void @collect.gc(ptr %rec)\n"
    "  ret void\n"
    "}\n"
    "define void @slot_borrow_untagged_record() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %frame = alloca [24 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot)"
    " \"pony.gc.borrow\"\n"
    "  store ptr %root, ptr %frame\n"
    "  %rec = call ptr asm \"\", \"=r,0\"(ptr %frame)\n"
    "  call void @collect.gc(ptr %rec)\n"
    "  ret void\n"
    "}\n"
    "define void @slot_borrow_finish_arg0() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot)"
    " \"pony.gc.borrow\"\n"
    "  call void @gc_finish_roots(ptr %root, ptr null)\n"
    "  ret void\n"
    "}\n"
    "define void @slot_borrow_stored_global() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot)"
    " \"pony.gc.borrow\"\n"
    "  store ptr %root, ptr @g\n"
    "  ret void\n"
    "}\n"
    "define void @slot_borrow_unused() {\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store ptr %p, ptr %slot\n"
    "  %root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot)"
    " \"pony.gc.borrow\"\n"
    "  ret void\n"
    "}\n"
    "!0 = !{}\n";

  llvm::LLVMContext context;
  llvm::SMDiagnostic err;
  auto module = llvm::parseAssemblyString(ir, err, context);
  ASSERT_NE(nullptr, module.get()) << err.getMessage().str();

  // Verify padding struct layouts match the test's assumptions.
  const llvm::DataLayout& dl = module->getDataLayout();
  auto* pad_fn = module->getFunction("loop_padding_not_overwrite");
  ASSERT_NE(nullptr, pad_fn);
  auto* pad_alloca =
    llvm::cast<llvm::AllocaInst>(&pad_fn->getEntryBlock().front());
  auto* pad_st = llvm::cast<llvm::StructType>(pad_alloca->getAllocatedType());
  ASSERT_EQ(16u,
    dl.getStructLayout(pad_st)->getElementOffset(1).getFixedValue());

  auto* nested_fn = module->getFunction("nested_padding_load");
  ASSERT_NE(nullptr, nested_fn);
  auto* nested_alloca =
    llvm::cast<llvm::AllocaInst>(&nested_fn->getEntryBlock().front());
  auto* nested_st =
    llvm::cast<llvm::StructType>(nested_alloca->getAllocatedType());
  ASSERT_EQ(8u,
    dl.getStructLayout(nested_st)->getElementOffset(1).getFixedValue());

  auto* tail_pad_fn = module->getFunction("struct_tail_padding_not_overwrite");
  ASSERT_NE(nullptr, tail_pad_fn);
  auto* tail_pad_alloca =
    llvm::cast<llvm::AllocaInst>(&tail_pad_fn->getEntryBlock().front());
  auto* tail_pad_st =
    llvm::cast<llvm::StructType>(tail_pad_alloca->getAllocatedType());
  ASSERT_EQ(16u, dl.getStructLayout(tail_pad_st)->getSizeInBytes()
    .getFixedValue());

  run_heap_to_stack_on(*module);

  const char* promoted[] = {
    "caller_slot_reload_field", "caller_slot_reload_whole",
    "callee_slot_reload", "loop_overwrite_nonzero_offset",
    "slot_borrow_gc_frame", "disjoint_tuple_slot_load",
    "struct_multifield_overwrite", "slot_borrow_gc_frame_md",
    "slot_borrow_gc_needs_poll", "slot_borrow_inlined_poll",
    "slot_borrow_chained_gc_frame", "slot_borrow_begins_collection",
    "slot_borrow_begins_collection_phi", "slot_borrow_tail_collecting"
  };
  for(const char* name : promoted)
  {
    llvm::Function* fn = module->getFunction(name);
    ASSERT_NE(nullptr, fn) << name;
    EXPECT_EQ((size_t)0, count_alloc_calls(*fn)) << name;
  }

  // Verify tail flag was cleared on collect.gc in slot_borrow_tail_collecting.
  llvm::Function* tc_fn = module->getFunction("slot_borrow_tail_collecting");
  ASSERT_NE(nullptr, tc_fn);
  bool found_collect = false;
  for(auto& bb : *tc_fn)
  {
    for(auto& inst : bb)
    {
      if(auto* ci = llvm::dyn_cast<llvm::CallInst>(&inst))
      {
        if((ci->getCalledFunction() != nullptr) &&
          (ci->getCalledFunction()->getName() == "collect.gc"))
        {
          found_collect = true;
          EXPECT_FALSE(ci->isTailCall());
        }
      }
    }
  }
  EXPECT_TRUE(found_collect);

  const char* kept[] = {
    "loop_padding_not_overwrite", "type_pun_load", "nested_padding_load",
    "partial_overlap_load", "nonconst_gep_tuple_caller",
    "nonconst_gep_tuple_callee", "callee_alloca_self_store",
    "callee_alloca_reload_escape", "slot_borrow_loaded_no_lifetime",
    "struct_tail_padding_not_overwrite", "misaligned_dyn_load_leaks_addr",
    "slot_lifetime_operand_bundle", "slot_memcpy_dest",
    "slot_borrow_frame_loaded", "slot_borrow_frame_non_gc_call",
    "slot_borrow_frame_non_generated_gc", "slot_borrow_frame_wrong_arg_pos",
    "slot_borrow_frame_addr_stored", "slot_borrow_sideeffect_record",
    "slot_borrow_untagged_record",
    "slot_borrow_finish_arg0", "slot_borrow_stored_global",
    "slot_borrow_unused", "slot_borrow_musttail_collecting",
    "slot_borrow_chained_gc_frame_escapes"
  };
  for(const char* name : kept)
  {
    llvm::Function* fn = module->getFunction(name);
    ASSERT_NE(nullptr, fn) << name;
    EXPECT_EQ((size_t)1, count_alloc_calls(*fn)) << name;
  }
}


TEST_F(CodegenOptimisationTest, HeapToStackTupleAlloca32Bit)
{
  const char* ir =
    "target datalayout = \"e-p:32:32-i64:64\"\n"
    "declare ptr @pony_ctx()\n"
    "declare noalias ptr @pony_alloc_small(ptr, i32)\n"
    "define i32 @loop_slot_32(i32 %n) {\n"
    "entry:\n"
    "  %slot = alloca { i32, ptr }, align 4\n"
    "  br label %loop\n"
    "loop:\n"
    "  %i = phi i32 [ 0, %entry ], [ %i1, %loop ]\n"
    "  %acc = phi i32 [ 0, %entry ], [ %acc1, %loop ]\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i32 %i, ptr %p\n"
    "  %t0 = insertvalue { i32, ptr } undef, i32 %i, 0\n"
    "  %t1 = insertvalue { i32, ptr } %t0, ptr %p, 1\n"
    "  store { i32, ptr } %t1, ptr %slot\n"
    "  %f1 = getelementptr inbounds { i32, ptr }, ptr %slot, i32 0, i32 1\n"
    "  %p2 = load ptr, ptr %f1\n"
    "  %v = load i32, ptr %p2\n"
    "  %acc1 = add i32 %acc, %v\n"
    "  %i1 = add i32 %i, 1\n"
    "  %done = icmp eq i32 %i1, %n\n"
    "  br i1 %done, label %exit, label %loop\n"
    "exit:\n"
    "  ret i32 %acc1\n"
    "}\n";

  llvm::LLVMContext context;
  llvm::SMDiagnostic err;
  auto module = llvm::parseAssemblyString(ir, err, context);
  ASSERT_NE(nullptr, module.get()) << err.getMessage().str();

  run_heap_to_stack_on(*module);

  EXPECT_EQ((size_t)0, count_alloc_calls(*module->getFunction("loop_slot_32")));
}


TEST_F(CodegenOptimisationTest, HeapToStackTupleArgumentRejected)
{
  std::string ir =
    "target datalayout = \"e-p:64:64-i64:64\"\n"
    "@g = global ptr null\n"
    "declare ptr @pony_ctx()\n"
    "declare noalias ptr @pony_alloc_small(ptr, i32)\n"
    "declare void @ponyint_gc_native_store(ptr captures(none)) memory(read)\n"
    "declare void @ext_capturing(ptr)\n"
    "declare void @sink_i64(i64)\n"
    "declare void @empty_fn()\n"
    "declare i32 @__gxx_personality_v0(...)\n"
    "declare void @gc_finish_roots(ptr, ptr captures(none))"
    " \"pony.gc.finish_roots\"\n"
    "define void @callee_store_global({ ptr, i64 } %t) noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  store ptr %p, ptr @g\n"
    "  ret void\n"
    "}\n"
    "define ptr @callee_ret_ptr({ ptr, i64 } %t) noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  ret ptr %p\n"
    "}\n"
    "define { ptr, i64 } @callee_ret_tuple({ ptr, i64 } %t) noinline {\n"
    "  ret { ptr, i64 } %t\n"
    "}\n"
    "define i1 @callee_cmp_other({ ptr, i64 } %t, ptr %q) noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  %r = icmp eq ptr %p, %q\n"
    "  ret i1 %r\n"
    "}\n"
    "define i1 @callee_cmp_other_ro({ ptr, i64 } %t, ptr %q)"
    " noinline memory(read) {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  %r = icmp eq ptr %p, %q\n"
    "  ret i1 %r\n"
    "}\n"
    "define void @callee_native_store({ ptr, i64 } %t) noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  call void @ponyint_gc_native_store(ptr %p)\n"
    "  ret void\n"
    "}\n"
    "define void @callee_ptrtoint({ ptr, i64 } %t) noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  %i = ptrtoint ptr %p to i64\n"
    "  call void @sink_i64(i64 %i)\n"
    "  ret void\n"
    "}\n"
    "define void @callee_ext_decl({ ptr, i64 } %t) noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  call void @ext_capturing(ptr %p)\n"
    "  ret void\n"
    "}\n"
    "define void @callee_indirect({ ptr, i64 } %t, ptr %fp) noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  call void %fp(ptr %p)\n"
    "  ret void\n"
    "}\n"
    "define available_externally i64 @callee_avail_ext({ ptr, i64 } %t)"
    " noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "define linkonce_odr i64 @callee_linkonce({ ptr, i64 } %t) noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "define weak i64 @callee_weak({ ptr, i64 } %t) noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @callee_noipa({ ptr, i64 } %t) noinline noipa {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "define void @callee_proto_mismatch({ i64, i64 } %x) noinline {\n"
    "  ret void\n"
    "}\n"
    "define void @callee_vararg({ ptr, i64 } %t, ...) noinline {\n"
    "  ret void\n"
    "}\n"
    "define void @read_field_void({ ptr, i64 } %t) noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  %v = load i64, ptr %p\n"
    "  call void @sink_i64(i64 %v)\n"
    "  ret void\n"
    "}\n"
    "define void @mr_a({ ptr, i64 } %t, i1 %c) noinline {\n"
    "  br i1 %c, label %go, label %done\n"
    "go:\n"
    "  call void @mr_b({ ptr, i64 } %t, i1 false)\n"
    "  br label %done\n"
    "done:\n"
    "  ret void\n"
    "}\n"
    "define void @mr_b({ ptr, i64 } %t, i1 %c) noinline {\n"
    "  br i1 %c, label %rec, label %esc\n"
    "rec:\n"
    "  call void @mr_a({ ptr, i64 } %t, i1 false)\n"
    "  ret void\n"
    "esc:\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  store ptr %p, ptr @g\n"
    "  ret void\n"
    "}\n"
    "define void @dual_slot_callee({ ptr, ptr } %t) noinline {\n"
    "  %p0 = extractvalue { ptr, ptr } %t, 0\n"
    "  %v = load i64, ptr %p0\n"
    "  call void @sink_i64(i64 %v)\n"
    "  %p1 = extractvalue { ptr, ptr } %t, 1\n"
    "  store ptr %p1, ptr @g\n"
    "  ret void\n"
    "}\n"
    "define void @callee_borrow_escape({ ptr, i64 } %t) noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  %b = call ptr asm sideeffect \"\", \"=r,0\"(ptr %p)"
    " \"pony.gc.borrow\"\n"
    "  store ptr %b, ptr @g\n"
    "  ret void\n"
    "}\n"
    "define i1 @callee_gep_cmp_fn({ ptr, i64 } %t, i64 %off) noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  %q = getelementptr i8, ptr %p, i64 %off\n"
    "  %r = icmp eq ptr %q, null\n"
    "  ret i1 %r\n"
    "}\n"
    "define i1 @is_null_ro(ptr captures(address_is_null) %p)"
    " noinline memory(none) {\n"
    "  %r = icmp eq ptr %p, null\n"
    "  ret i1 %r\n"
    "}\n"
    "define i1 @callee_cmp_null_ro({ ptr, i64 } %t) noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  %r = icmp eq ptr %p, null\n"
    "  ret i1 %r\n"
    "}\n"
    "define void @callee_invokes_escape({ ptr, i64 } %t)"
    " noinline personality ptr @__gxx_personality_v0 {\n"
    "entry:\n"
    "  invoke void @callee_store_global({ ptr, i64 } %t)\n"
    "    to label %ok unwind label %err\n"
    "ok:\n"
    "  ret void\n"
    "err:\n"
    "  %lp = landingpad { ptr, i32 } cleanup\n"
    "  ret void\n"
    "}\n";
  ir +=
    "define void @store_global() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  call void @callee_store_global({ ptr, i64 } %t)\n"
    "  ret void\n"
    "}\n"
    "define ptr @return_ptr() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %r = call ptr @callee_ret_ptr({ ptr, i64 } %t)\n"
    "  ret ptr %r\n"
    "}\n"
    "define { ptr, i64 } @return_tuple() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %r = call { ptr, i64 } @callee_ret_tuple({ ptr, i64 } %t)\n"
    "  ret { ptr, i64 } %r\n"
    "}\n"
    "define i1 @cmp_other(ptr %q) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %r = call i1 @callee_cmp_other({ ptr, i64 } %t, ptr %q)\n"
    "  ret i1 %r\n"
    "}\n"
    "define i1 @cmp_other_readonly(ptr %q) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %r = call i1 @callee_cmp_other_ro({ ptr, i64 } %t, ptr %q)\n"
    "  ret i1 %r\n"
    "}\n"
    "define void @native_store_check() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  call void @callee_native_store({ ptr, i64 } %t)\n"
    "  ret void\n"
    "}\n"
    "define void @ptrtoint_in_callee() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  call void @callee_ptrtoint({ ptr, i64 } %t)\n"
    "  ret void\n"
    "}\n"
    "define void @ext_decl() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  call void @callee_ext_decl({ ptr, i64 } %t)\n"
    "  ret void\n"
    "}\n"
    "define void @indirect_call(ptr %fp) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  call void @callee_indirect({ ptr, i64 } %t, ptr %fp)\n"
    "  ret void\n"
    "}\n"
    "define i64 @available_externally_callee() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %r = call i64 @callee_avail_ext({ ptr, i64 } %t)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @linkonce_odr_callee() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %r = call i64 @callee_linkonce({ ptr, i64 } %t)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @weak_callee() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %r = call i64 @callee_weak({ ptr, i64 } %t)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @noipa_callee() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %r = call i64 @callee_noipa({ ptr, i64 } %t)\n"
    "  ret i64 %r\n"
    "}\n"
    "define void @mismatched_proto() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  call void @callee_proto_mismatch({ ptr, i64 } %t)\n"
    "  ret void\n"
    "}\n"
    "define void @vararg_callee() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  call void ({ ptr, i64 }, ...) @callee_vararg({ ptr, i64 } %t)\n"
    "  ret void\n"
    "}\n"
    "define void @operand_bundle() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  call void @empty_fn() [ \"deopt\"({ ptr, i64 } %t) ]\n"
    "  ret void\n"
    "}\n"
    "define void @callee_position() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  call void %p()\n"
    "  ret void\n"
    "}\n"
    "define void @vector_gep(<2 x i64> %idx) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %v = getelementptr i8, ptr %p, <2 x i64> %idx\n"
    "  ret void\n"
    "}\n";
  ir +=
    "define void @gc_jump_tuple() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  tail call void @read_field_void({ ptr, i64 } %t) #0\n"
    "  ret void\n"
    "}\n"
    "define void @musttail_tuple({ ptr, i64 } %unused) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  musttail call void @read_field_void({ ptr, i64 } %t)\n"
    "  ret void\n"
    "}\n"
    "define void @loop_reuse_tuple(i64 %n) {\n"
    "entry:\n"
    "  br label %loop\n"
    "loop:\n"
    "  %i = phi i64 [ 0, %entry ], [ %i1, %loop ]\n"
    "  %prev = phi { ptr, i64 } [ zeroinitializer, %entry ], [ %t, %loop ]\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  call void @read_field_void({ ptr, i64 } %prev)\n"
    "  %i1 = add i64 %i, 1\n"
    "  %done = icmp eq i64 %i1, %n\n"
    "  br i1 %done, label %exit, label %loop\n"
    "exit:\n"
    "  ret void\n"
    "}\n"
    "define void @mutual_rec_capture(i1 %cond) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  call void @mr_a({ ptr, i64 } %t, i1 %cond)\n"
    "  ret void\n"
    "}\n"
    "define void @dual_slot_one_escapes() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t0 = insertvalue { ptr, ptr } undef, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, ptr } %t0, ptr %p, 1\n"
    "  call void @dual_slot_callee({ ptr, ptr } %t1)\n"
    "  ret void\n"
    "}\n"
    "define void @depth_cap_exceeded() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %a1 = insertvalue { ptr } undef, ptr %p, 0\n"
    "  %a2 = insertvalue { { ptr } } undef, { ptr } %a1, 0\n"
    "  %a3 = insertvalue { { { ptr } } } undef, { { ptr } } %a2, 0\n"
    "  %a4 = insertvalue { { { { ptr } } } } undef, { { { ptr } } } %a3, 0\n"
    "  %a5 = insertvalue { { { { { ptr } } } } } undef,"
    " { { { { ptr } } } } %a4, 0\n"
    "  %a6 = insertvalue { { { { { { ptr } } } } } } undef,"
    " { { { { { ptr } } } } } %a5, 0\n"
    "  %a7 = insertvalue { { { { { { { ptr } } } } } } } undef,"
    " { { { { { { ptr } } } } } } %a6, 0\n"
    "  %a8 = insertvalue { { { { { { { { ptr } } } } } } } } undef,"
    " { { { { { { { ptr } } } } } } } %a7, 0\n"
    "  %a9 = insertvalue { { { { { { { { { ptr } } } } } } } } } undef,"
    " { { { { { { { { ptr } } } } } } } } %a8, 0\n"
    "  %a10 = insertvalue { { { { { { { { { { ptr } } } } } } } } } } undef,"
    " { { { { { { { { { ptr } } } } } } } } } %a9, 0\n"
    "  %a11 = insertvalue"
    " { { { { { { { { { { { ptr } } } } } } } } } } } undef,"
    " { { { { { { { { { { ptr } } } } } } } } } } %a10, 0\n"
    "  %a12 = insertvalue"
    " { { { { { { { { { { { { ptr } } } } } } } } } } } } undef,"
    " { { { { { { { { { { { ptr } } } } } } } } } } } %a11, 0\n"
    "  %a13 = insertvalue"
    " { { { { { { { { { { { { { ptr } } } } } } } } } } } } } undef,"
    " { { { { { { { { { { { { ptr } } } } } } } } } } } } %a12, 0\n"
    "  %a14 = insertvalue"
    " { { { { { { { { { { { { { { ptr } } } } } } } } } } } } } } undef,"
    " { { { { { { { { { { { { { ptr } } } } } } } } } } } } } %a13, 0\n"
    "  %a15 = insertvalue"
    " { { { { { { { { { { { { { { { ptr } } } } } } } } } } } } } } } undef,"
    " { { { { { { { { { { { { { { ptr } } } } } } } } } } } } } } %a14, 0\n"
    "  %a16 = insertvalue"
    " { { { { { { { { { { { { { { { { ptr } } } } } } } } } } } } } } } }"
    " undef,"
    " { { { { { { { { { { { { { { { ptr } } } } } } } } } } } } } } } %a15, 0\n"
    "  %a17 = insertvalue"
    " { { { { { { { { { { { { { { { { { ptr } } } } } } } } } } } } } } } } }"
    " undef,"
    " { { { { { { { { { { { { { { { { ptr } } } } } } } } } } } } } } } }"
    " %a16, 0\n"
    "  %e = extractvalue"
    " { { { { { { { { { { { { { { { { { ptr } } } } } } } } } } } } } } } } }"
    " %a17, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0\n"
    "  store i64 1, ptr %e\n"
    "  ret void\n"
    "}\n"
    "define void @callee_borrow_escape_caller() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  call void @callee_borrow_escape({ ptr, i64 } %t)\n"
    "  ret void\n"
    "}\n"
    "define void @caller_borrow_escape() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %b = call ptr asm sideeffect \"\", \"=r,0\"(ptr %p)"
    " \"pony.gc.borrow\"\n"
    "  store ptr %b, ptr @g\n"
    "  ret void\n"
    "}\n"
    "define void @musttail_finish_roots(ptr %poll, ptr %unused) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %b = call ptr asm sideeffect \"\", \"=r,0\"(ptr %p)"
    " \"pony.gc.borrow\"\n"
    "  musttail call void @gc_finish_roots(ptr %poll, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define i1 @callee_gep_cmp(i64 %off) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %r = call i1 @callee_gep_cmp_fn({ ptr, i64 } %t, i64 %off)\n"
    "  ret i1 %r\n"
    "}\n"
    "define i1 @caller_gep_cmp(i64 %off) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %q = getelementptr i8, ptr %p, i64 %off\n"
    "  %r = icmp eq ptr %q, null\n"
    "  ret i1 %r\n"
    "}\n"
    "define void @invoke_tuple_rejected()"
    " personality ptr @__gxx_personality_v0 {\n"
    "entry:\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  invoke void @callee_store_global({ ptr, i64 } %t)\n"
    "    to label %ok unwind label %err\n"
    "ok:\n"
    "  ret void\n"
    "err:\n"
    "  %lp = landingpad { ptr, i32 } cleanup\n"
    "  ret void\n"
    "}\n"
    "define i1 @offset_ptr_readonly_helper(i64 %off) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %q = getelementptr i8, ptr %p, i64 %off\n"
    "  %r = call i1 @is_null_ro(ptr %q)\n"
    "  ret i1 %r\n"
    "}\n"
    "define i1 @offset_tuple_cmp_after_base(i64 %off) {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t0 = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %r0 = call i1 @callee_cmp_null_ro({ ptr, i64 } %t0)\n"
    "  %q1 = getelementptr i8, ptr %p, i64 %off\n"
    "  %t1 = insertvalue { ptr, i64 } undef, ptr %q1, 0\n"
    "  %r1 = call i1 @callee_cmp_null_ro({ ptr, i64 } %t1)\n"
    "  %r = xor i1 %r0, %r1\n"
    "  ret i1 %r\n"
    "}\n"
    "define void @can_be_reused_nondom_phi_succ(i1 %c0, i1 %c1) {\n"
    "entry:\n"
    "  br i1 %c0, label %loop, label %other\n"
    "other:\n"
    "  br label %merge\n"
    "loop:\n"
    "  %prev = phi { ptr, i64 } [ zeroinitializer, %entry ], [ %cur, %back ]\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %a = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %tup = insertvalue { ptr, i64 } undef, ptr %a, 0\n"
    "  br label %merge\n"
    "merge:\n"
    "  %m = phi { ptr, i64 } [ %prev, %loop ], [ zeroinitializer, %other ]\n"
    "  %cur = phi { ptr, i64 } [ %tup, %loop ], [ zeroinitializer, %other ]\n"
    "  br i1 %c1, label %back, label %exit\n"
    "back:\n"
    "  br label %loop\n"
    "exit:\n"
    "  call void @read_field_void({ ptr, i64 } %m)\n"
    "  call void @read_field_void({ ptr, i64 } %cur)\n"
    "  ret void\n"
    "}\n"
    "define void @callee_invoke_rejected() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  call void @callee_invokes_escape({ ptr, i64 } %t)\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.gc.jump\" }\n";

  llvm::LLVMContext context;
  llvm::SMDiagnostic err;
  auto module = llvm::parseAssemblyString(ir, err, context);
  ASSERT_NE(nullptr, module.get()) << err.getMessage().str();

  run_heap_to_stack_on(*module);

  const char* kept[] = {
    "store_global", "return_ptr", "return_tuple", "cmp_other",
    "cmp_other_readonly", "native_store_check", "ptrtoint_in_callee",
    "ext_decl", "indirect_call", "available_externally_callee",
    "linkonce_odr_callee", "weak_callee", "noipa_callee", "mismatched_proto",
    "vararg_callee", "operand_bundle", "callee_position", "vector_gep",
    "gc_jump_tuple", "musttail_tuple", "loop_reuse_tuple",
    "mutual_rec_capture", "dual_slot_one_escapes", "depth_cap_exceeded",
    "callee_borrow_escape_caller", "caller_borrow_escape",
    "musttail_finish_roots", "callee_gep_cmp", "caller_gep_cmp",
    "invoke_tuple_rejected", "offset_ptr_readonly_helper",
    "offset_tuple_cmp_after_base", "can_be_reused_nondom_phi_succ",
    "callee_invoke_rejected"
  };

  for(const char* name : kept)
  {
    llvm::Function* fn = module->getFunction(name);
    ASSERT_NE(nullptr, fn) << name;
    EXPECT_EQ((size_t)1, count_alloc_calls(*fn)) << name;
  }
}


TEST_F(CodegenOptimisationTest, HeapToStackArrayAggregate)
{
  std::string ir =
    "target datalayout = \"e-p:64:64-i16:16-i64:64\"\n"
    "declare ptr @pony_ctx()\n"
    "declare noalias ptr @pony_alloc_small(ptr, i32)\n"
    "declare void @sink_i64(i64)\n"
    "define i64 @read_arr_elem([2 x { ptr, i64 }] %a) noinline {\n"
    "  %p = extractvalue [2 x { ptr, i64 }] %a, 1, 0\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @array_slot_reload_whole(i64 %n) {\n"
    "  %slot = alloca [2 x { ptr, i64 }], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %n, ptr %p\n"
    "  %a = insertvalue [2 x { ptr, i64 }] zeroinitializer, ptr %p, 1, 0\n"
    "  store [2 x { ptr, i64 }] %a, ptr %slot\n"
    "  %re = load [2 x { ptr, i64 }], ptr %slot\n"
    "  %r = call i64 @read_arr_elem([2 x { ptr, i64 }] %re)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @array_slot_reload_elem(i64 %n) {\n"
    "  %slot = alloca [2 x { ptr, i64 }], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %n, ptr %p\n"
    "  %a = insertvalue [2 x { ptr, i64 }] zeroinitializer, ptr %p, 1, 0\n"
    "  store [2 x { ptr, i64 }] %a, ptr %slot\n"
    "  %e1 = getelementptr inbounds [2 x { ptr, i64 }], ptr %slot,"
    " i32 0, i32 1, i32 0\n"
    "  %q = load ptr, ptr %e1\n"
    "  %v = load i64, ptr %q\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @array_loop_overwrite_head_mid_tail(i64 %n, i1 %cond) {\n"
    "entry:\n"
    "  %slot = alloca [16 x i8], align 8\n"
    "  br label %loop\n"
    "loop:\n"
    "  %i = phi i64 [ 0, %entry ], [ %i1, %cont ]\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %i, ptr %p\n"
    "  br i1 %cond, label %do_store, label %do_over\n"
    "do_store:\n"
    "  %off1 = getelementptr i8, ptr %slot, i64 1\n"
    "  store ptr %p, ptr %off1, align 1\n"
    "  br label %cont\n"
    "do_over:\n"
    "  store [8 x i16] zeroinitializer, ptr %slot\n"
    "  %off1b = getelementptr i8, ptr %slot, i64 1\n"
    "  %re = load ptr, ptr %off1b, align 1\n"
    "  %v = load i64, ptr %re\n"
    "  call void @sink_i64(i64 %v)\n"
    "  br label %cont\n"
    "cont:\n"
    "  %i1 = add i64 %i, 1\n"
    "  %done = icmp eq i64 %i1, %n\n"
    "  br i1 %done, label %exit, label %loop\n"
    "exit:\n"
    "  ret i64 %i1\n"
    "}\n"
    "define i64 @array_middle_tail_padding_not_overwrite(i64 %n, i1 %cond)"
    " {\n"
    "entry:\n"
    "  %slot = alloca [3 x { i64, i8 }], align 8\n"
    "  br label %loop\n"
    "loop:\n"
    "  %i = phi i64 [ 0, %entry ], [ %i1, %cont ]\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %i, ptr %p\n"
    "  br i1 %cond, label %do_store, label %do_pad\n"
    "do_store:\n"
    "  %off24 = getelementptr i8, ptr %slot, i64 24\n"
    "  store ptr %p, ptr %off24\n"
    "  br label %cont\n"
    "do_pad:\n"
    "  store [3 x { i64, i8 }] zeroinitializer, ptr %slot\n"
    "  %off24b = getelementptr i8, ptr %slot, i64 24\n"
    "  %re = load ptr, ptr %off24b\n"
    "  %v = load i64, ptr %re\n"
    "  call void @sink_i64(i64 %v)\n"
    "  br label %cont\n"
    "cont:\n"
    "  %i1 = add i64 %i, 1\n"
    "  %done = icmp eq i64 %i1, %n\n"
    "  br i1 %done, label %exit, label %loop\n"
    "exit:\n"
    "  ret i64 %i1\n"
    "}\n"
    "define i64 @array_internal_padding_not_overwrite(i64 %n, i1 %cond) {\n"
    "entry:\n"
    "  %slot = alloca [3 x { i8, i64 }], align 8\n"
    "  br label %loop\n"
    "loop:\n"
    "  %i = phi i64 [ 0, %entry ], [ %i1, %cont ]\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %i, ptr %p\n"
    "  br i1 %cond, label %do_store, label %do_pad\n"
    "do_store:\n"
    "  %off16 = getelementptr i8, ptr %slot, i64 16\n"
    "  store ptr %p, ptr %off16\n"
    "  br label %cont\n"
    "do_pad:\n"
    "  store [3 x { i8, i64 }] zeroinitializer, ptr %slot\n"
    "  %off16b = getelementptr i8, ptr %slot, i64 16\n"
    "  %re = load ptr, ptr %off16b\n"
    "  %v = load i64, ptr %re\n"
    "  call void @sink_i64(i64 %v)\n"
    "  br label %cont\n"
    "cont:\n"
    "  %i1 = add i64 %i, 1\n"
    "  %done = icmp eq i64 %i1, %n\n"
    "  br i1 %done, label %exit, label %loop\n"
    "exit:\n"
    "  ret i64 %i1\n"
    "}\n"
    "define void @array_padding_reload() {\n"
    "  %slot = alloca [2 x { i8, i64 }], align 8\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %off4 = getelementptr i8, ptr %slot, i64 4\n"
    "  store ptr %p, ptr %off4, align 4\n"
    "  %re = load [2 x { i8, i64 }], ptr %slot\n"
    "  %x = extractvalue [2 x { i8, i64 }] %re, 0, 1\n"
    "  call void @sink_i64(i64 %x)\n"
    "  ret void\n"
    "}\n";
  ir +=
    "define i64 @array_tail_padding_not_overwrite(i64 %n, i1 %cond) {\n"
    "entry:\n"
    "  %slot = alloca [2 x { i8, i64 }], align 8\n"
    "  br label %loop\n"
    "loop:\n"
    "  %i = phi i64 [ 0, %entry ], [ %i1, %cont ]\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %i, ptr %p\n"
    "  br i1 %cond, label %do_store, label %do_pad\n"
    "do_store:\n"
    "  %off12 = getelementptr i8, ptr %slot, i64 12\n"
    "  store ptr %p, ptr %off12, align 4\n"
    "  br label %cont\n"
    "do_pad:\n"
    "  store [2 x { i8, i64 }] zeroinitializer, ptr %slot\n"
    "  %off12b = getelementptr i8, ptr %slot, i64 12\n"
    "  %re = load ptr, ptr %off12b, align 4\n"
    "  %v = load i64, ptr %re\n"
    "  call void @sink_i64(i64 %v)\n"
    "  br label %cont\n"
    "cont:\n"
    "  %i1 = add i64 %i, 1\n"
    "  %done = icmp eq i64 %i1, %n\n"
    "  br i1 %done, label %exit, label %loop\n"
    "exit:\n"
    "  ret i64 %i1\n"
    "}\n"
    "define i64 @array_middle_padding_not_overwrite(i64 %n, i1 %cond) {\n"
    "entry:\n"
    "  %slot = alloca [3 x { i8, i16, i8, i8 }], align 8\n"
    "  br label %loop\n"
    "loop:\n"
    "  %i = phi i64 [ 0, %entry ], [ %i1, %cont ]\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  store i64 %i, ptr %p\n"
    "  br i1 %cond, label %do_store, label %do_pad\n"
    "do_store:\n"
    "  %off5 = getelementptr i8, ptr %slot, i64 5\n"
    "  store ptr %p, ptr %off5, align 1\n"
    "  br label %cont\n"
    "do_pad:\n"
    "  store [3 x { i8, i16, i8, i8 }] zeroinitializer, ptr %slot\n"
    "  %off5b = getelementptr i8, ptr %slot, i64 5\n"
    "  %re = load ptr, ptr %off5b, align 1\n"
    "  %v = load i64, ptr %re\n"
    "  call void @sink_i64(i64 %v)\n"
    "  br label %cont\n"
    "cont:\n"
    "  %i1 = add i64 %i, 1\n"
    "  %done = icmp eq i64 %i1, %n\n"
    "  br i1 %done, label %exit, label %loop\n"
    "exit:\n"
    "  ret i64 %i1\n"
    "}\n";

  llvm::LLVMContext context;
  llvm::SMDiagnostic err;
  auto module = llvm::parseAssemblyString(ir, err, context);
  ASSERT_NE(nullptr, module.get()) << err.getMessage().str();

  const llvm::DataLayout& dl = module->getDataLayout();
  auto* mid_fn =
    module->getFunction("array_middle_tail_padding_not_overwrite");
  ASSERT_NE(nullptr, mid_fn);
  auto* mid_arr = llvm::cast<llvm::ArrayType>(
    llvm::cast<llvm::AllocaInst>(&mid_fn->getEntryBlock().front())
      ->getAllocatedType());
  ASSERT_EQ(16u, dl.getTypeAllocSize(mid_arr->getElementType())
    .getFixedValue());

  auto* int_fn = module->getFunction("array_internal_padding_not_overwrite");
  ASSERT_NE(nullptr, int_fn);
  auto* int_arr = llvm::cast<llvm::ArrayType>(
    llvm::cast<llvm::AllocaInst>(&int_fn->getEntryBlock().front())
      ->getAllocatedType());
  auto* int_st = llvm::cast<llvm::StructType>(int_arr->getElementType());
  ASSERT_EQ(8u,
    dl.getStructLayout(int_st)->getElementOffset(1).getFixedValue());

  auto* mid_pad_fn =
    module->getFunction("array_middle_padding_not_overwrite");
  ASSERT_NE(nullptr, mid_pad_fn);
  auto* mid_pad_arr = llvm::cast<llvm::ArrayType>(
    llvm::cast<llvm::AllocaInst>(&mid_pad_fn->getEntryBlock().front())
      ->getAllocatedType());
  auto* mid_pad_st =
    llvm::cast<llvm::StructType>(mid_pad_arr->getElementType());
  ASSERT_EQ(6u, dl.getTypeAllocSize(mid_pad_st).getFixedValue());
  ASSERT_EQ(2u,
    dl.getStructLayout(mid_pad_st)->getElementOffset(1).getFixedValue());

  run_heap_to_stack_on(*module);

  EXPECT_EQ((size_t)0,
    count_alloc_calls(*module->getFunction("array_slot_reload_whole")));
  EXPECT_EQ((size_t)0,
    count_alloc_calls(*module->getFunction("array_slot_reload_elem")));
  EXPECT_EQ((size_t)0, count_alloc_calls(
    *module->getFunction("array_loop_overwrite_head_mid_tail")));

  EXPECT_EQ((size_t)1, count_alloc_calls(*mid_fn));
  EXPECT_EQ((size_t)1, count_alloc_calls(*int_fn));
  EXPECT_EQ((size_t)1,
    count_alloc_calls(*module->getFunction("array_padding_reload")));
  EXPECT_EQ((size_t)1, count_alloc_calls(
    *module->getFunction("array_tail_padding_not_overwrite")));
  EXPECT_EQ((size_t)1, count_alloc_calls(*mid_pad_fn));
}


TEST_F(CodegenOptimisationTest, HeapToStackBudgets)
{
  // Build IR programmatically to exercise MAX_CALLEE_ARGS (64),
  // MAX_CALLEE_STEPS (512), and MAX_CALLER_STEPS (4096) with passing controls.
  std::string ir =
    "target datalayout = \"e-p:64:64-i64:64\"\n"
    "declare ptr @pony_ctx()\n"
    "declare noalias ptr @pony_alloc_small(ptr, i32)\n"
    "define i64 @chain_leaf({ ptr, i64 } %t) noinline {\n"
    "  %p = extractvalue { ptr, i64 } %t, 0\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n";

  // 64-callee chain: chain_63 -> chain_62 -> ... -> chain_1 -> chain_leaf
  // (64 callees total -> promoted).
  // 65-callee chain: chain_64 -> chain_63 -> ... -> chain_leaf
  // (65 callees total -> exceeds MAX_CALLEE_ARGS = 64 -> kept on heap).
  for(int i = 1; i <= 64; ++i)
  {
    std::string next = (i == 1) ? "chain_leaf" :
      ("chain_" + std::to_string(i - 1));
    ir += "define i64 @chain_" + std::to_string(i) +
      "({ ptr, i64 } %t) noinline {\n"
      "  %r = call i64 @" + next + "({ ptr, i64 } %t)\n"
      "  ret i64 %r\n"
      "}\n";
  }

  ir +=
    "define i64 @call_chain_64() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %r = call i64 @chain_63({ ptr, i64 } %t)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @call_chain_65() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %r = call i64 @chain_64({ ptr, i64 } %t)\n"
    "  ret i64 %r\n"
    "}\n";

  // Callee with 20 loads (promoted) vs 600 loads (> MAX_CALLEE_STEPS = 512,
  // kept on heap).
  auto add_step_callee = [&](const char* name, int loads) {
    ir += std::string("define i64 @") + name + "({ ptr, i64 } %t) noinline {\n"
      "  %p = extractvalue { ptr, i64 } %t, 0\n";
    for(int i = 0; i < loads; ++i)
    {
      ir += "  %v" + std::to_string(i) + " = load i64, ptr %p\n";
    }
    ir += "  ret i64 %v" + std::to_string(loads - 1) + "\n}\n";
  };

  add_step_callee("steps_small", 20);
  add_step_callee("steps_over_budget", 600);

  ir +=
    "define i64 @call_steps_small() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %r = call i64 @steps_small({ ptr, i64 } %t)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @call_steps_over_budget() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %t = insertvalue { ptr, i64 } undef, ptr %p, 0\n"
    "  %r = call i64 @steps_over_budget({ ptr, i64 } %t)\n"
    "  ret i64 %r\n"
    "}\n";

  // Exponential 2-tuple DAG in caller: depth 5 (32 paths -> promoted control)
  // vs depth 14 (16,384 paths -> exceeds MAX_CALLER_STEPS = 4096, kept on
  // heap without hanging).
  ir += "%d1 = type { ptr, ptr }\n";
  for(int i = 2; i <= 14; ++i)
  {
    ir += "%d" + std::to_string(i) + " = type { %d" + std::to_string(i - 1) +
      ", %d" + std::to_string(i - 1) + " }\n";
  }
  auto add_dag_fn = [&](const char* name, int depth) {
    ir += std::string("define void @") + name + "() {\n"
      "  %c = call ptr @pony_ctx()\n"
      "  %v0 = call ptr @pony_alloc_small(ptr %c, i32 0)\n";
    for(int i = 1; i <= depth; ++i)
    {
      std::string ty = "%d" + std::to_string(i);
      std::string prev_ty = (i == 1) ? "ptr" : ("%d" + std::to_string(i - 1));
      std::string prev_v = "%v" + std::to_string(i - 1);
      ir += "  %a" + std::to_string(i) + " = insertvalue " + ty + " undef, " +
        prev_ty + " " + prev_v + ", 0\n";
      ir += "  %v" + std::to_string(i) + " = insertvalue " + ty + " %a" +
        std::to_string(i) + ", " + prev_ty + " " + prev_v + ", 1\n";
    }
    ir += "  ret void\n}\n";
  };
  add_dag_fn("caller_small_dag", 5);
  add_dag_fn("caller_exp_dag", 14);

  llvm::LLVMContext context;
  llvm::SMDiagnostic err;
  auto module = llvm::parseAssemblyString(ir, err, context);
  ASSERT_NE(nullptr, module.get()) << err.getMessage().str();

  run_heap_to_stack_on(*module);

  EXPECT_EQ((size_t)0,
    count_alloc_calls(*module->getFunction("call_chain_64")));
  EXPECT_EQ((size_t)1,
    count_alloc_calls(*module->getFunction("call_chain_65")));
  EXPECT_EQ((size_t)0,
    count_alloc_calls(*module->getFunction("call_steps_small")));
  EXPECT_EQ((size_t)1,
    count_alloc_calls(*module->getFunction("call_steps_over_budget")));
  EXPECT_EQ((size_t)0,
    count_alloc_calls(*module->getFunction("caller_small_dag")));
  EXPECT_EQ((size_t)1,
    count_alloc_calls(*module->getFunction("caller_exp_dag")));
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
        if(guard == nullptr || guard->getCalledFunction() == nullptr)
          continue;
        auto name = guard->getCalledFunction()->getName();
        EXPECT_FALSE(name == "ponyint_gc_native_alias" &&
          function.getName().contains("Slot$ref_replace"));
        auto next = inst.getNextNode();
        // The runtime needs the address that the store writes to.
        auto store = llvm::dyn_cast_or_null<llvm::StoreInst>(next);
        if(name == "ponyint_gc_native_store" &&
          function.getName().contains("Slot$ref_replace") &&
          store != nullptr && guard->arg_size() == 1 &&
          guard->getArgOperand(0) == store->getPointerOperand())
          guarded_store = true;
        auto callback = llvm::dyn_cast_or_null<llvm::CallBase>(next);
        if(name == "ponyint_gc_native_alias" &&
          function.getName().contains("Main$tag_invoke") &&
          callback != nullptr && callback->isIndirectCall())
          guarded_callback = true;
      }
    }
  }
  EXPECT_TRUE(guarded_store);
  EXPECT_TRUE(guarded_callback);
}

TEST_F(CodegenOptimisationTest, EachStructReferenceStoreHasItsOwnCheck)
{
  const char* src =
    "class Payload\n"
    "struct Slot\n"
    "  var payload: Payload = Payload\n"
    "class Pair\n"
    "  fun set(a: Slot, b: Slot, p: Payload) =>\n"
    "    a.payload = p\n"
    "    b.payload = p\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Pair.set(Slot, Slot, Payload)\n";

  TEST_COMPILE(src);
  bool saw_set = false;
  std::vector<llvm::Value*> checked;
  unsigned stores = 0;
  for(auto& function : *llvm::unwrap(compile->module))
  {
    if(!function.getName().contains("Pair$box_set"))
      continue;
    saw_set = true;
    for(auto& block : function)
    {
      for(auto& inst : block)
      {
        auto call = llvm::dyn_cast<llvm::CallBase>(&inst);
        if(call == nullptr || call->getCalledFunction() == nullptr)
          continue;
        auto name = call->getCalledFunction()->getName();
        EXPECT_NE(name, "ponyint_gc_native_alias");
        if(name != "ponyint_gc_native_store")
          continue;
        stores++;
        auto store =
          llvm::dyn_cast_or_null<llvm::StoreInst>(inst.getNextNode());
        if(store != nullptr && call->arg_size() == 1 &&
          call->getArgOperand(0) == store->getPointerOperand())
          checked.push_back(call->getArgOperand(0));
      }
    }
  }
  EXPECT_TRUE(saw_set);
  // Each store has a call with its own address, right before it.
  EXPECT_EQ(stores, 2u);
  ASSERT_EQ(checked.size(), 2u);
  EXPECT_NE(checked[0], checked[1]);
}

TEST_F(CodegenOptimisationTest, NullAndUnknownPointerStores)
{
  for(std::string element : {"None", "U8"})
  {
    SCOPED_TRACE(element);
    std::string src =
      "type Bytes is Pointer[" + element + "]\n"
      "type MaybeSlot is NullablePointer[Slot]\n"
      "struct Slot\n"
      "  var p: Bytes = Bytes\n"
      "  var n: MaybeSlot = MaybeSlot.none()\n"
      "  fun ref replace(value: Bytes) => p = value\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Slot.replace(opaque(Bytes))\n"
      "  fun opaque(p: Bytes): Bytes => p\n";
    TEST_COMPILE(src.c_str());
    bool saw_constructor = false;
    bool guarded_store = false;
    bool guarded_result = false;
    for(auto& fn : *llvm::unwrap(compile->module))
    {
      bool constructor = fn.getName().contains("Slot$iso_create");
      saw_constructor |= constructor;
      for(auto& inst : llvm::instructions(fn))
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
        if(call == nullptr || call->getCalledFunction() == nullptr)
          continue;
        auto name = call->getCalledFunction()->getName();
        bool store_guard = name == "ponyint_gc_native_store";
        if(!store_guard && (name != "ponyint_gc_native_alias"))
          continue;
        // The constructor stores only null, which needs neither call.
        EXPECT_FALSE(constructor);
        EXPECT_FALSE(!store_guard &&
          fn.getName().contains("Slot$ref_replace"));
        auto* store =
          llvm::dyn_cast_or_null<llvm::StoreInst>(inst.getNextNode());
        if(store_guard && fn.getName().contains("Slot$ref_replace") &&
          store != nullptr && call->arg_size() == 1 &&
          call->getArgOperand(0) == store->getPointerOperand())
          guarded_store = true;
        auto* prev = llvm::dyn_cast_or_null<llvm::CallBase>(inst.getPrevNode());
        if(!store_guard &&
          prev != nullptr && prev->getCalledFunction() != nullptr &&
          prev->getCalledFunction()->getName().contains("Main$ref_opaque"))
          guarded_result = true;
      }
    }
    EXPECT_TRUE(saw_constructor);
    EXPECT_TRUE(guarded_store);
    // A trace keeps what a Pointer[U8] points at.
    EXPECT_EQ(element == "None", guarded_result);
  }
}

// The check counts in the tests that use compile_slot_methods depend on what
// the inliner in codegen's pipeline inlines. If a count changes at an LLVM
// upgrade, look at the IR. The change is a safety regression only if an
// allocation count after HeapToStack drops while a check remains.

// A store that writes through a field address of an object that the function
// allocates writes inside a heap chunk, so codegen's optimization passes
// remove its check. With no check left, HeapToStack can move the object to
// the stack.
TEST_F(CodegenOptimisationTest, NewStructStoreHasNoCheckAndLeavesTheHeap)
{
  DO(compile_slot_methods(
    "  fun run(p: Payload, n: U64): Payload =>\n"
    "    let s = Slot(p)\n"
    "    s.payload = p\n"
    "    s.payload\n"));

  auto* run = function_containing("Runner$box_run");
  ASSERT_NE(nullptr, run);
  EXPECT_EQ(0u, count_store_checks(*run));
  ASSERT_EQ(1u, count_alloc_calls(*run));
  DO(run_heap_to_stack());
  EXPECT_EQ(0u, count_alloc_calls(*run));
}

// The struct is an embed field of the new object, so the store's address is
// two field offsets away from the allocation.
TEST_F(CodegenOptimisationTest, StoreIntoStructEmbeddedInNewObjectHasNoCheck)
{
  DO(compile_slot_methods(
    "  fun run(p: Payload, n: U64): Payload =>\n"
    "    let h = Holder(p)\n"
    "    h.slot.payload = p\n"
    "    h.slot.payload\n"
    "class Holder\n"
    "  var pad: U64 = 0\n"
    "  embed slot: Slot\n"
    "  new create(p: Payload) => slot = Slot(p)\n"));

  auto* run = function_containing("Runner$box_run");
  ASSERT_NE(nullptr, run);
  EXPECT_EQ(0u, count_store_checks(*run));
  ASSERT_EQ(1u, count_alloc_calls(*run));
  DO(run_heap_to_stack());
  EXPECT_EQ(0u, count_alloc_calls(*run));
}

// A struct on the stack is outside the Pony heap, so a checked store into it
// would turn off collection during behaviors for the actor. Where a store's
// check stays, the check must keep the struct on the heap.
TEST_F(CodegenOptimisationTest, StoreIntoOneOfTwoNewStructsKeepsCheckAndHeap)
{
  DO(compile_slot_methods(
    "  fun run(p: Payload, n: U64): Payload =>\n"
    "    let a = Slot(p)\n"
    "    let b = Slot(p)\n"
    "    let s = if n > 2 then a else b end\n"
    "    s.payload = p\n"
    "    s.payload\n"));

  auto* run = function_containing("Runner$box_run");
  ASSERT_NE(nullptr, run);
  // The two constructors' checks are gone.
  EXPECT_EQ(1u, count_store_checks(*run));
  ASSERT_EQ(2u, count_alloc_calls(*run));
  DO(run_heap_to_stack());
  EXPECT_EQ(2u, count_alloc_calls(*run));
}

TEST_F(CodegenOptimisationTest, StoreIntoStructReplacedInLoopKeepsCheckAndHeap)
{
  DO(compile_slot_methods(
    "  fun run(p: Payload, n: U64): Payload =>\n"
    "    var s = Slot(p)\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      s.payload = p\n"
    "      if (i and 1) == 0 then s = Slot(p) end\n"
    "      i = i + 1\n"
    "    end\n"
    "    s.payload = p\n"
    "    s.payload\n"));

  auto* run = function_containing("Runner$box_run");
  ASSERT_NE(nullptr, run);
  EXPECT_EQ(2u, count_store_checks(*run));
  ASSERT_EQ(2u, count_alloc_calls(*run));
  DO(run_heap_to_stack());
  EXPECT_EQ(2u, count_alloc_calls(*run));
}

// The checked store is in a method that gets the struct as an argument.
// HeapToStack then reads the capture attribute that LLVM infers for that
// method's parameter. peek and get are the control: a method that only reads
// its argument lets the caller's struct move to the stack.
TEST_F(CodegenOptimisationTest, CheckedStoreInCalleeKeepsCallerObjectOnHeap)
{
  DO(compile_slot_methods(
    "  fun run(p: Payload, n: U64): Payload =>\n"
    "    let s = Slot(p)\n"
    "    set(s, p)\n"
    "    s.payload\n"
    "  fun \\noinline\\ set(s: Slot, p: Payload) => s.payload = p\n"
    "  fun peek(p: Payload): Payload =>\n"
    "    let s = Slot(p)\n"
    "    get(s)\n"
    "  fun \\noinline\\ get(s: Slot): Payload => s.payload\n",
    "    Runner.run(Payload, 3)\n"
    "    Runner.peek(Payload)\n"));

  auto* set = function_containing("Runner$box_set");
  ASSERT_NE(nullptr, set);
  EXPECT_EQ(1u, count_store_checks(*set));
  auto* run = function_containing("Runner$box_run");
  ASSERT_NE(nullptr, run);
  EXPECT_EQ(0u, count_store_checks(*run));
  ASSERT_EQ(1u, count_alloc_calls(*run));
  auto* peek = function_containing("Runner$box_peek");
  ASSERT_NE(nullptr, peek);
  EXPECT_EQ(0u, count_store_checks(*peek));
  ASSERT_EQ(1u, count_alloc_calls(*peek));
  // The control means something only while get stays a call.
  auto calls_get = [&]()
  {
    for(auto& block : *peek)
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if((call->getCalledFunction() != nullptr) &&
            call->getCalledFunction()->getName().contains("Runner$box_get"))
            return true;
    return false;
  };
  ASSERT_TRUE(calls_get());

  DO(run_function_attrs());
  DO(run_heap_to_stack());
  EXPECT_TRUE(calls_get());
  EXPECT_EQ(0u, count_alloc_calls(*peek));
  EXPECT_EQ(1u, count_alloc_calls(*run));
}

// A constructor only runs on new memory, so a store into a field of `this`
// needs no check there, whether or not the constructor is inlined. A later
// store into the object needs none either: its address comes from the
// allocation, not from the result of the constructor call. A constructor can't
// have a \noinline\ annotation, so the test marks the constructor's function.
TEST_F(CodegenOptimisationTest, ConstructorNotInlinedHasNoStoreChecks)
{
  DO(compile_slot_methods(
    "  fun run(p: Payload, n: U64): Payload =>\n"
    "    let s = Slot(p)\n"
    "    s.payload = p\n"
    "    s.payload\n",
    "    Runner.run(Payload, 3)\n",
    "Slot$ref_create"));

  auto* create = function_containing("Slot$ref_create");
  ASSERT_NE(nullptr, create);
  EXPECT_EQ(0u, count_store_checks(*create));
  auto* run = function_containing("Runner$box_run");
  ASSERT_NE(nullptr, run);
  EXPECT_EQ(0u, count_store_checks(*run));
  EXPECT_EQ(1u, count_alloc_calls(*run));
}

// Codegen leaves the check out before any pass runs. It only does that for a
// store through `this`, into the object in construction or an object embedded
// in it.
TEST_F(CodegenOptimisationTest, OnlyStoresThroughThisInConstructorsHaveNoCheck)
{
  const char* src =
    "class Payload\n"
    "struct Inner\n"
    "  var payload: Payload\n"
    "  new create(p: Payload) => payload = p\n"
    "struct Outer\n"
    "  embed inner: Inner\n"
    "  var payload: Payload\n"
    "  new create(p: Payload) =>\n"
    "    inner = Inner(p)\n"
    "    payload = p\n"
    "    inner.payload = p\n"
    "    this.inner.payload = p\n"
    "  new nested(p: Payload, n: U64) =>\n"
    "    inner = Inner(p)\n"
    "    if n == 1 then payload = p else payload = p end\n"
    "    while n == 2 do payload = p end\n"
    "    try payload = p; error else payload = p end\n"
    "    match n | 3 => payload = p else inner.payload = p end\n"
    "  new other_object(p: Payload, that: Outer) =>\n"
    "    inner = Inner(p)\n"
    "    payload = p\n"
    "    that.payload = p\n"
    "    if true then that.inner.payload = p end\n"
    "  new partial(p: Payload) ? =>\n"
    "    inner = Inner(p)\n"
    "    payload = p\n"
    "    if false then error end\n"
    "  fun ref set(p: Payload) =>\n"
    "    payload = p\n"
    "    inner.payload = p\n"
    "class Holder\n"
    "  embed inner: Inner\n"
    "  new create(p: Payload) =>\n"
    "    inner = Inner(p)\n"
    "    inner.payload = p\n"
    "actor Main\n"
    "  embed inner: Inner\n"
    "  new create(env: Env) =>\n"
    "    let p: Payload ref = Payload\n"
    "    inner = Inner(p)\n"
    "    inner.payload = p\n"
    "    let o: Outer ref = Outer(p)\n"
    "    Outer.nested(p, 1)\n"
    "    Outer.other_object(p, o)\n"
    "    try Outer.partial(p)? end\n"
    "    o.set(p)\n"
    "    Holder(p)";

  opt.release = true;
  TEST_COMPILE(src);

  // An actor's constructor has two functions with this name.
  auto checks = [&](const char* name) -> size_t
  {
    size_t functions = 0;
    size_t count = 0;

    for(auto& function : *llvm::unwrap(compile->module))
    {
      if(function.isDeclaration() || !function.getName().contains(name))
        continue;

      functions++;
      count += count_store_checks(function);
    }

    EXPECT_NE(0u, functions) << name;
    return count;
  };

  EXPECT_EQ(0u, checks("Inner$ref_create"));
  EXPECT_EQ(0u, checks("Outer$ref_create"));
  EXPECT_EQ(0u, checks("Outer$ref_nested"));
  EXPECT_EQ(2u, checks("Outer$ref_other_object"));
  EXPECT_EQ(0u, checks("Outer$ref_partial"));
  EXPECT_EQ(2u, checks("Outer$ref_set"));
  EXPECT_EQ(0u, checks("Holder$ref_create"));
  EXPECT_EQ(0u, checks("Main$tag_create"));
}

// The value of a partial constructor call is the new object too.
TEST_F(CodegenOptimisationTest, StoreAfterPartialConstructorHasNoCheck)
{
  const char* src =
    "class Payload\n"
    "struct Slot\n"
    "  var payload: Payload\n"
    "  new partial(p: Payload, n: U64) ? =>\n"
    "    payload = p\n"
    "    if n == 1 then error end\n"
    "class Runner\n"
    "  fun run(p: Payload, n: U64): Payload ? =>\n"
    "    let s = Slot.partial(p, n)?\n"
    "    s.payload = p\n"
    "    s.payload\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try Runner.run(Payload, 3)? end";

  opt.release = true;
  TEST_COMPILE(src);
  auto* constructor = function_containing("Slot$ref_partial");
  ASSERT_NE(nullptr, constructor);
  constructor->addFnAttr(llvm::Attribute::NoInline);
  DO(optimise());

  auto* run = function_containing("Runner$box_run");
  ASSERT_NE(nullptr, run);
  EXPECT_EQ(0u, count_store_checks(*run));
}

namespace
{
  struct TaggedNumberCase
  {
    const char* name;
    // The body of a function that takes the new object %p. %n is an argument.
    const char* body;
  };

  std::string tagged_number_ir(const TaggedNumberCase& test_case,
    const char* layout)
  {
    return std::string("target datalayout = \"") + layout + "\"\n"
      "@global = external global i8\n"
      "declare ptr @pony_ctx()\n"
      "declare noalias ptr @pony_alloc_small(ptr, i32)\n"
      "declare void @sink(i64)\n"
      "declare i1 @is_null_elsewhere(ptr captures(address_is_null))"
      " memory(none)\n"
      "define i1 @is_null(ptr captures(address_is_null) %p)"
      " noinline memory(none) {\n"
      "  %r = icmp eq ptr %p, null\n"
      "  ret i1 %r\n"
      "}\n"
      "define i64 @number_or_field(ptr %k) noinline {\n"
      "  %tagged = icmp slt ptr %k, null\n"
      "  br i1 %tagged, label %number, label %object\n"
      "number:\n"
      "  %i = ptrtoint ptr %k to i64\n"
      "  ret i64 %i\n"
      "object:\n"
      "  %v = load i64, ptr %k\n"
      "  ret i64 %v\n"
      "}\n"
      "define i64 @number_if_object(ptr %k) noinline {\n"
      "  %tagged = icmp slt ptr %k, null\n"
      "  br i1 %tagged, label %number, label %object\n"
      "number:\n"
      "  ret i64 0\n"
      "object:\n"
      "  %i = ptrtoint ptr %k to i64\n"
      "  ret i64 %i\n"
      "}\n"
      "define i64 @frozen_number(ptr %k) noinline {\n"
      "  %q = freeze ptr %k\n"
      "  %tagged = icmp slt ptr %q, null\n"
      "  %i = ptrtoint ptr %q to i64\n"
      "  %s = select i1 %tagged, i64 %i, i64 7\n"
      "  ret i64 %s\n"
      "}\n"
      "define i64 @frozen_address(ptr %k) noinline {\n"
      "  %q = freeze ptr %k\n"
      "  %i = ptrtoint ptr %q to i64\n"
      "  ret i64 %i\n"
      "}\n"
      "define i1 @tuple_is_global({ ptr, i64 } %t) noinline {\n"
      "  %k = extractvalue { ptr, i64 } %t, 0\n"
      "  %r = icmp eq ptr %k, @global\n"
      "  ret i1 %r\n"
      "}\n"
      "define i1 @tuple_is_tagged({ ptr, i64 } %t) noinline {\n"
      "  %k = extractvalue { ptr, i64 } %t, 0\n"
      "  %r = icmp slt ptr %k, null\n"
      "  ret i1 %r\n"
      "}\n"
      "define i64 @f(i64 %n, ptr %other) {\n"
      "entry:\n"
      "  %c = call ptr @pony_ctx()\n"
      "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n" +
      test_case.body + "}\n";
  }

  const char* const layout_64 = "e-p:64:64-i64:64";
  const char* const layout_32 = "e-p:32:32-i64:64";
}

class HeapToStackTaggedNumberTest : public CodegenOptimisationTest
{
protected:
  static size_t allocs_left(const TaggedNumberCase& test_case,
    const char* layout)
  {
    llvm::LLVMContext context;
    llvm::SMDiagnostic err;
    auto module = llvm::parseAssemblyString(
      tagged_number_ir(test_case, layout), err, context);

    if(module == nullptr)
    {
      ADD_FAILURE() << test_case.name << ": " << err.getMessage().str();
      return (size_t)-1;
    }

    run_heap_to_stack_on(*module);
    return count_alloc_calls(*module->getFunction("f"));
  }
};

// A match of an object against a number tests the tag bit of the pointer and
// reads the number only if the bit is set. An object's address never has the
// bit set, so neither keeps the object on the heap.
TEST_F(HeapToStackTaggedNumberTest, MovesObject)
{
  const TaggedNumberCase cases[] =
  {
    {"field_tag_test",
      "  %q = getelementptr inbounds i8, ptr %p, i64 8\n"
      "  %r = icmp slt ptr %q, null\n"
      "  %z = zext i1 %r to i64\n"
      "  ret i64 %z\n"},
    {"field_of_field_tag_test",
      "  %q = getelementptr inbounds i8, ptr %p, i64 8\n"
      "  %q2 = getelementptr inbounds i8, ptr %q, i64 8\n"
      "  %r = icmp slt ptr %q2, null\n"
      "  %z = zext i1 %r to i64\n"
      "  ret i64 %z\n"},
    {"field_null_test_in_call",
      "  %q = getelementptr inbounds i8, ptr %p, i64 8\n"
      "  %r = call i1 @is_null(ptr %q)\n"
      "  %z = zext i1 %r to i64\n"
      "  ret i64 %z\n"},
    {"field_null_test_elsewhere",
      "  %q = getelementptr inbounds i8, ptr %p, i64 8\n"
      "  %r = call i1 @is_null_elsewhere(ptr %q)\n"
      "  %z = zext i1 %r to i64\n"
      "  ret i64 %z\n"},
    {"number_behind_test",
      "  %r = icmp slt ptr %p, null\n"
      "  br i1 %r, label %number, label %object\n"
      "number:\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  ret i64 %i\n"
      "object:\n"
      "  ret i64 0\n"},
    {"field_number_behind_test_of_an_equal_address",
      "  %q = getelementptr inbounds i8, ptr %p, i64 8\n"
      "  %q2 = getelementptr inbounds i8, ptr %p, i64 8\n"
      "  %r = icmp slt ptr %q, null\n"
      "  br i1 %r, label %number, label %object\n"
      "number:\n"
      "  %i = ptrtoint ptr %q2 to i64\n"
      "  ret i64 %i\n"
      "object:\n"
      "  ret i64 0\n"},
    {"number_used_after_join",
      "  %r = icmp slt ptr %p, null\n"
      "  br i1 %r, label %number, label %join\n"
      "number:\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  br label %join\n"
      "join:\n"
      "  %s = phi i64 [ %i, %number ], [ 7, %entry ]\n"
      "  ret i64 %s\n"},
    {"number_two_blocks_behind_test",
      "  %r = icmp slt ptr %p, null\n"
      "  br i1 %r, label %number, label %object\n"
      "number:\n"
      "  %big = icmp sgt i64 %n, 10\n"
      "  br i1 %big, label %read, label %object\n"
      "read:\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  ret i64 %i\n"
      "object:\n"
      "  ret i64 0\n"},
    {"number_selected_by_test",
      "  %r = icmp slt ptr %p, null\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  %low = and i64 %i, 4294967295\n"
      "  %sum = add i64 %low, %n\n"
      "  %s = select i1 %r, i64 %sum, i64 7\n"
      "  ret i64 %s\n"},
    {"number_in_callee",
      "  %s = call i64 @number_or_field(ptr %p)\n"
      "  ret i64 %s\n"},
    {"field_number_in_callee",
      "  %q = getelementptr inbounds i8, ptr %p, i64 8\n"
      "  %s = call i64 @number_or_field(ptr %q)\n"
      "  ret i64 %s\n"},
    {"object_or_number",
      "  %c0 = icmp sgt i64 %n, 10\n"
      "  br i1 %c0, label %use_object, label %join\n"
      "use_object:\n"
      "  br label %join\n"
      "join:\n"
      "  %k = phi ptr [ %p, %use_object ], [ %other, %entry ]\n"
      "  %r = icmp slt ptr %k, null\n"
      "  br i1 %r, label %number, label %object\n"
      "number:\n"
      "  %i = ptrtoint ptr %k to i64\n"
      "  ret i64 %i\n"
      "object:\n"
      "  ret i64 0\n"},
    {"field_tag_test_through_slot",
      "  %slot = alloca ptr\n"
      "  %q = getelementptr inbounds i8, ptr %p, i64 8\n"
      "  store ptr %q, ptr %slot\n"
      "  %k = load ptr, ptr %slot\n"
      "  %r = icmp slt ptr %k, null\n"
      "  %z = zext i1 %r to i64\n"
      "  ret i64 %z\n"},
    {"field_tag_test_through_tuple",
      "  %q = getelementptr inbounds i8, ptr %p, i64 8\n"
      "  %t = insertvalue { ptr, i64 } undef, ptr %q, 0\n"
      "  %r = call i1 @tuple_is_tagged({ ptr, i64 } %t)\n"
      "  %z = zext i1 %r to i64\n"
      "  ret i64 %z\n"},
    {"number_four_blocks_behind_test",
      "  %r = icmp slt ptr %p, null\n"
      "  %big = icmp sgt i64 %n, 10\n"
      "  br i1 %r, label %b1, label %object\n"
      "b1:\n"
      "  br i1 %big, label %b2, label %object\n"
      "b2:\n"
      "  br i1 %big, label %b3, label %object\n"
      "b3:\n"
      "  br i1 %big, label %b4, label %object\n"
      "b4:\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  ret i64 %i\n"
      "object:\n"
      "  ret i64 0\n"},
    {"number_read_before_test",
      "  %r = icmp slt ptr %p, null\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  br i1 %r, label %number, label %object\n"
      "number:\n"
      "  ret i64 %i\n"
      "object:\n"
      "  ret i64 0\n"},
    {"number_compared_then_selected",
      "  %r = icmp slt ptr %p, null\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  %c0 = icmp ugt i64 %i, 5\n"
      "  %a = select i1 %c0, i64 1, i64 2\n"
      "  %s = select i1 %r, i64 %a, i64 7\n"
      "  ret i64 %s\n"},
    {"number_compared_and_tested",
      "  %r = icmp slt ptr %p, null\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  %c0 = icmp eq i64 %i, 5\n"
      "  %b = and i1 %r, %c0\n"
      "  %s = select i1 %b, i64 1, i64 7\n"
      "  ret i64 %s\n"},
    {"number_clamped",
      "  %r = icmp slt ptr %p, null\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  %m = call i64 @llvm.umax.i64(i64 %i, i64 9)\n"
      "  %s = select i1 %r, i64 %m, i64 7\n"
      "  ret i64 %s\n"},
    {"frozen_in_callee",
      "  %s = call i64 @frozen_number(ptr %p)\n"
      "  ret i64 %s\n"},
    {"frozen_object",
      "  %q = freeze ptr %p\n"
      "  %r = icmp slt ptr %q, null\n"
      "  br i1 %r, label %number, label %object\n"
      "number:\n"
      "  %i = ptrtoint ptr %q to i64\n"
      "  ret i64 %i\n"
      "object:\n"
      "  %v = load i64, ptr %q\n"
      "  ret i64 %v\n"}
  };

  for(const TaggedNumberCase& test_case : cases)
    EXPECT_EQ((size_t)0, allocs_left(test_case, layout_64)) << test_case.name;
}

// Each of these is close to a case above, but its result can depend on where
// the object is.
TEST_F(HeapToStackTaggedNumberTest, KeepsObjectWhoseAddressMatters)
{
  const TaggedNumberCase cases[] =
  {
    {"any_offset_tag_test",
      "  %q = getelementptr i8, ptr %p, i64 %n\n"
      "  %r = icmp slt ptr %q, null\n"
      "  %z = zext i1 %r to i64\n"
      "  ret i64 %z\n"},
    {"field_of_any_offset_tag_test",
      "  %q = getelementptr i8, ptr %p, i64 %n\n"
      "  %q2 = getelementptr inbounds i8, ptr %q, i64 8\n"
      "  %r = icmp slt ptr %q2, null\n"
      "  %z = zext i1 %r to i64\n"
      "  ret i64 %z\n"},
    {"any_offset_of_field_null_test_in_call",
      "  %q = getelementptr inbounds i8, ptr %p, i64 8\n"
      "  %q2 = getelementptr i8, ptr %q, i64 %n\n"
      "  %r = call i1 @is_null(ptr %q2)\n"
      "  %z = zext i1 %r to i64\n"
      "  ret i64 %z\n"},
    {"any_offset_null_test_elsewhere",
      "  %q = getelementptr i8, ptr %p, i64 %n\n"
      "  %r = call i1 @is_null_elsewhere(ptr %q)\n"
      "  %z = zext i1 %r to i64\n"
      "  ret i64 %z\n"},
    {"any_offset_number_behind_its_own_test",
      "  %q = getelementptr i8, ptr %p, i64 %n\n"
      "  %r = icmp slt ptr %q, null\n"
      "  br i1 %r, label %number, label %object\n"
      "number:\n"
      "  %i = ptrtoint ptr %q to i64\n"
      "  ret i64 %i\n"
      "object:\n"
      "  ret i64 0\n"},
    {"field_equals_global",
      "  %q = getelementptr inbounds i8, ptr %p, i64 32\n"
      "  %r = icmp eq ptr %q, @global\n"
      "  %z = zext i1 %r to i64\n"
      "  ret i64 %z\n"},
    {"number_if_not_tagged",
      "  %r = icmp slt ptr %p, null\n"
      "  br i1 %r, label %number, label %object\n"
      "number:\n"
      "  ret i64 0\n"
      "object:\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  ret i64 %i\n"},
    {"number_on_both_sides",
      "  %r = icmp slt ptr %p, null\n"
      "  br i1 %r, label %both, label %both\n"
      "both:\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  ret i64 %i\n"},
    {"number_after_join",
      "  %r = icmp slt ptr %p, null\n"
      "  br i1 %r, label %number, label %join\n"
      "number:\n"
      "  br label %join\n"
      "join:\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  ret i64 %i\n"},
    {"number_behind_test_of_another_pointer",
      "  %r = icmp slt ptr %other, null\n"
      "  br i1 %r, label %number, label %object\n"
      "number:\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  ret i64 %i\n"
      "object:\n"
      "  ret i64 0\n"},
    {"number_behind_null_test",
      "  %r = icmp ne ptr %p, null\n"
      "  br i1 %r, label %number, label %object\n"
      "number:\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  ret i64 %i\n"
      "object:\n"
      "  ret i64 0\n"},
    {"number_selected_if_not_tagged",
      "  %r = icmp slt ptr %p, null\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  %s = select i1 %r, i64 7, i64 %i\n"
      "  ret i64 %s\n"},
    {"number_selected_by_another_pointer",
      "  %r = icmp slt ptr %other, null\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  %s = select i1 %r, i64 %i, i64 7\n"
      "  ret i64 %s\n"},
    {"number_selected_and_passed",
      "  %r = icmp slt ptr %p, null\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  %low = and i64 %i, 4294967295\n"
      "  call void @sink(i64 %low)\n"
      "  %s = select i1 %r, i64 %low, i64 7\n"
      "  ret i64 %s\n"},
    {"number_in_callee_if_not_tagged",
      "  %s = call i64 @number_if_object(ptr %p)\n"
      "  ret i64 %s\n"},
    {"object_or_number_if_not_tagged",
      "  %c0 = icmp sgt i64 %n, 10\n"
      "  br i1 %c0, label %use_object, label %join\n"
      "use_object:\n"
      "  br label %join\n"
      "join:\n"
      "  %k = phi ptr [ %p, %use_object ], [ %other, %entry ]\n"
      "  %r = icmp slt ptr %k, null\n"
      "  br i1 %r, label %number, label %object\n"
      "number:\n"
      "  ret i64 0\n"
      "object:\n"
      "  %i = ptrtoint ptr %k to i64\n"
      "  ret i64 %i\n"},
    {"number_behind_test_of_the_last_iteration",
      "  br label %loop\n"
      "loop:\n"
      "  %last = phi ptr [ %other, %entry ], [ %new, %loop_end ]\n"
      "  %r = icmp slt ptr %last, null\n"
      "  %new = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
      "  br i1 %r, label %number, label %loop_end\n"
      "number:\n"
      "  %i = ptrtoint ptr %new to i64\n"
      "  ret i64 %i\n"
      "loop_end:\n"
      "  %c0 = icmp sgt i64 %n, 10\n"
      "  br i1 %c0, label %loop, label %done\n"
      "done:\n"
      "  ret i64 0\n"},
    {"field_equals_global_through_slot",
      "  %slot = alloca ptr\n"
      "  %q = getelementptr inbounds i8, ptr %p, i64 32\n"
      "  store ptr %q, ptr %slot\n"
      "  %k = load ptr, ptr %slot\n"
      "  %r = icmp eq ptr %k, @global\n"
      "  %z = zext i1 %r to i64\n"
      "  ret i64 %z\n"},
    {"field_equals_global_through_tuple",
      "  %q = getelementptr inbounds i8, ptr %p, i64 32\n"
      "  %t = insertvalue { ptr, i64 } undef, ptr %q, 0\n"
      "  %r = call i1 @tuple_is_global({ ptr, i64 } %t)\n"
      "  %z = zext i1 %r to i64\n"
      "  ret i64 %z\n"},
    {"any_offset_tag_test_through_slot",
      "  %slot = alloca ptr\n"
      "  %q = getelementptr i8, ptr %p, i64 %n\n"
      "  store ptr %q, ptr %slot\n"
      "  %k = load ptr, ptr %slot\n"
      "  %r = icmp slt ptr %k, null\n"
      "  %z = zext i1 %r to i64\n"
      "  ret i64 %z\n"},
    {"any_offset_tag_test_through_tuple",
      "  %q = getelementptr i8, ptr %p, i64 %n\n"
      "  %t = insertvalue { ptr, i64 } undef, ptr %q, 0\n"
      "  %r = call i1 @tuple_is_tagged({ ptr, i64 } %t)\n"
      "  %z = zext i1 %r to i64\n"
      "  ret i64 %z\n"},
    {"number_turned_back_into_a_pointer",
      "  %r = icmp slt ptr %p, null\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  %q = inttoptr i64 %i to ptr\n"
      "  %v = load i64, ptr %q\n"
      "  %s = select i1 %r, i64 %i, i64 %v\n"
      "  ret i64 %s\n"},
    {"number_divides",
      "  %r = icmp slt ptr %p, null\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  %low = and i64 %i, 4096\n"
      "  %d = udiv i64 1, %low\n"
      "  %s = select i1 %r, i64 %d, i64 7\n"
      "  ret i64 %s\n"},
    {"number_read_before_test_of_object",
      "  %r = icmp slt ptr %p, null\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  br i1 %r, label %number, label %object\n"
      "number:\n"
      "  ret i64 0\n"
      "object:\n"
      "  ret i64 %i\n"},
    {"number_read_before_test_and_used_twice",
      "  %r = icmp slt ptr %p, null\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  br i1 %r, label %number, label %object\n"
      "number:\n"
      "  ret i64 %i\n"
      "object:\n"
      "  ret i64 %i\n"},
    {"number_compared_or_tested",
      "  %r = icmp slt ptr %p, null\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  %c0 = icmp eq i64 %i, 5\n"
      "  %b = or i1 %r, %c0\n"
      "  %s = select i1 %b, i64 1, i64 7\n"
      "  ret i64 %s\n"},
    {"number_compared_and_other",
      "  %r = icmp slt ptr %p, null\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  %c0 = icmp eq i64 %i, 5\n"
      "  %c1 = icmp eq i64 %n, 5\n"
      "  %b = and i1 %c1, %c0\n"
      "  %s = select i1 %b, i64 1, i64 7\n"
      "  ret i64 %s\n"},
    {"number_compared_in_branch",
      "  %r = icmp slt ptr %p, null\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  %c0 = icmp eq i64 %i, 5\n"
      "  br i1 %c0, label %five, label %other_number\n"
      "five:\n"
      "  ret i64 1\n"
      "other_number:\n"
      "  ret i64 0\n"},
    {"number_clamped_and_returned",
      "  %r = icmp slt ptr %p, null\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  %m = call i64 @llvm.umax.i64(i64 %i, i64 9)\n"
      "  ret i64 %m\n"},
    {"number_joined_from_object",
      "  %r = icmp slt ptr %p, null\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  br i1 %r, label %number, label %object\n"
      "number:\n"
      "  br label %join\n"
      "object:\n"
      "  br label %join\n"
      "join:\n"
      "  %s = phi i64 [ 7, %number ], [ %i, %object ]\n"
      "  ret i64 %s\n"},
    {"frozen_in_callee_and_returned",
      "  %s = call i64 @frozen_address(ptr %p)\n"
      "  ret i64 %s\n"},
    {"frozen_object_returned",
      "  %q = freeze ptr %p\n"
      "  %i = ptrtoint ptr %q to i64\n"
      "  ret i64 %i\n"}
  };

  for(const TaggedNumberCase& test_case : cases)
    EXPECT_EQ((size_t)1, allocs_left(test_case, layout_64)) << test_case.name;
}

// The result of each of these doesn't depend on where the object is, but the
// search for the tag test doesn't find it.
TEST_F(HeapToStackTaggedNumberTest, KeepsObjectIfTestIsNotFound)
{
  const TaggedNumberCase cases[] =
  {
    {"number_five_blocks_behind_test",
      "  %r = icmp slt ptr %p, null\n"
      "  %big = icmp sgt i64 %n, 10\n"
      "  br i1 %r, label %b1, label %object\n"
      "b1:\n"
      "  br i1 %big, label %b2, label %object\n"
      "b2:\n"
      "  br i1 %big, label %b3, label %object\n"
      "b3:\n"
      "  br i1 %big, label %b4, label %object\n"
      "b4:\n"
      "  br i1 %big, label %b5, label %object\n"
      "b5:\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  ret i64 %i\n"
      "object:\n"
      "  ret i64 0\n"},
    {"any_offset_number_behind_test",
      "  %q = getelementptr i8, ptr %p, i64 %n\n"
      "  %r = icmp slt ptr %p, null\n"
      "  br i1 %r, label %number, label %object\n"
      "number:\n"
      "  %i = ptrtoint ptr %q to i64\n"
      "  ret i64 %i\n"
      "object:\n"
      "  ret i64 0\n"},
    {"number_joined",
      "  %r = icmp slt ptr %p, null\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  br i1 %r, label %number, label %object\n"
      "number:\n"
      "  br label %join\n"
      "object:\n"
      "  br label %join\n"
      "join:\n"
      "  %s = phi i64 [ %i, %number ], [ 7, %object ]\n"
      "  ret i64 %s\n"},
    {"number_selected_by_inverted_test",
      "  %r = icmp sge ptr %p, null\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  %s = select i1 %r, i64 7, i64 %i\n"
      "  ret i64 %s\n"},
    {"number_selected_by_combined_test",
      "  %r = icmp slt ptr %p, null\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  %c0 = icmp sgt i64 %n, 10\n"
      "  %b = and i1 %r, %c0\n"
      "  %s = select i1 %b, i64 %i, i64 7\n"
      "  ret i64 %s\n"}
  };

  for(const TaggedNumberCase& test_case : cases)
    EXPECT_EQ((size_t)1, allocs_left(test_case, layout_64)) << test_case.name;
}

// The search for the tag test that a read depends on stops after 16 uses of the
// number.
TEST_F(HeapToStackTaggedNumberTest, LimitsUsesOfNumber)
{
  for(int uses = 16; uses <= 17; uses++)
  {
    std::string body =
      "  %r = icmp slt ptr %p, null\n"
      "  %i0 = ptrtoint ptr %p to i64\n";

    // The select is the last use.
    for(int i = 1; i < uses; i++)
      body += "  %i" + std::to_string(i) + " = add i64 %i" +
        std::to_string(i - 1) + ", %n\n";

    body += "  %s = select i1 %r, i64 %i" + std::to_string(uses - 1) +
      ", i64 7\n"
      "  ret i64 %s\n";

    TaggedNumberCase test_case = {"uses", body.c_str()};
    EXPECT_EQ((size_t)(uses - 16), allocs_left(test_case, layout_64)) << uses;
  }
}

// A 32-bit target has no tagged numbers, and an address there can have the top
// bit set. In the cases that read a number, the tag test alone also keeps the
// object on the heap.
TEST_F(HeapToStackTaggedNumberTest, KeepsObjectOn32Bit)
{
  const TaggedNumberCase cases[] =
  {
    {"field_tag_test",
      "  %q = getelementptr inbounds i8, ptr %p, i32 8\n"
      "  %r = icmp slt ptr %q, null\n"
      "  %z = zext i1 %r to i64\n"
      "  ret i64 %z\n"},
    {"number_behind_test",
      "  %r = icmp slt ptr %p, null\n"
      "  br i1 %r, label %number, label %object\n"
      "number:\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  ret i64 %i\n"
      "object:\n"
      "  ret i64 0\n"},
    {"number_selected_by_test",
      "  %r = icmp slt ptr %p, null\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  %s = select i1 %r, i64 %i, i64 7\n"
      "  ret i64 %s\n"}
  };

  for(const TaggedNumberCase& test_case : cases)
    EXPECT_EQ((size_t)1, allocs_left(test_case, layout_32)) << test_case.name;
}

// pony_alloc returns null for size 0, and a stack address is never null.
TEST_F(HeapToStackTaggedNumberTest, KeepsEmptyAllocation)
{
  const char* ir =
    "target datalayout = \"e-p:64:64-i64:64\"\n"
    "declare ptr @pony_ctx()\n"
    "declare noalias ptr @pony_alloc(ptr, i64)\n"
    "define i1 @empty() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc(ptr %c, i64 0)\n"
    "  %r = icmp eq ptr %p, null\n"
    "  ret i1 %r\n"
    "}\n"
    "define i1 @one_byte() {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc(ptr %c, i64 1)\n"
    "  %r = icmp eq ptr %p, null\n"
    "  ret i1 %r\n"
    "}\n";

  llvm::LLVMContext context;
  llvm::SMDiagnostic err;
  auto module = llvm::parseAssemblyString(ir, err, context);
  ASSERT_NE(nullptr, module.get()) << err.getMessage().str();

  run_heap_to_stack_on(*module);

  auto stack_objects = [&](const char* name)
  {
    return llvm::count_if(module->getFunction(name)->getEntryBlock(),
      [](llvm::Instruction& inst)
      {
        return llvm::isa<llvm::AllocaInst>(inst);
      });
  };

  EXPECT_EQ(0, stack_objects("empty"));
  EXPECT_EQ(1, stack_objects("one_byte"));
}

// HeapToStack keeps an object on the heap when a call to
// ponyint_gc_native_store takes its address, whatever attributes that
// function has. @g is the control: the same attributes on another function
// allow the move.
TEST_F(CodegenOptimisationTest, HeapToStackKeepsObjectWithNativeStoreCheck)
{
  const char* ir =
    "declare ptr @pony_ctx()\n"
    "declare noalias ptr @pony_alloc_small(ptr, i32)\n"
    "declare void @ponyint_gc_native_store(ptr captures(none)) memory(read)\n"
    "declare void @other(ptr captures(none)) memory(read)\n"
    "define void @f(ptr %v) {\n"
    "entry:\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  call void @ponyint_gc_native_store(ptr %p)\n"
    "  store ptr %v, ptr %p\n"
    "  ret void\n"
    "}\n"
    "define void @field(ptr %v) {\n"
    "entry:\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %q = getelementptr inbounds i8, ptr %p, i64 8\n"
    "  call void @ponyint_gc_native_store(ptr %q)\n"
    "  store ptr %v, ptr %q\n"
    "  ret void\n"
    "}\n"
    "define void @phi(ptr %v, i1 %b) {\n"
    "entry:\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  br i1 %b, label %other, label %join\n"
    "other:\n"
    "  br label %join\n"
    "join:\n"
    "  %q = phi ptr [ %p, %entry ], [ %v, %other ]\n"
    "  call void @ponyint_gc_native_store(ptr %q)\n"
    "  store ptr %v, ptr %q\n"
    "  ret void\n"
    "}\n"
    "define void @g(ptr %v) {\n"
    "entry:\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  call void @other(ptr %p)\n"
    "  store ptr %v, ptr %p\n"
    "  ret void\n"
    "}\n";

  llvm::LLVMContext context;
  llvm::SMDiagnostic err;
  auto module = llvm::parseAssemblyString(ir, err, context);
  ASSERT_NE(nullptr, module.get()) << err.getMessage().str();

  run_heap_to_stack_on(*module);

  EXPECT_EQ((size_t)1, count_alloc_calls(*module->getFunction("f")));
  EXPECT_EQ((size_t)1, count_alloc_calls(*module->getFunction("field")));
  EXPECT_EQ((size_t)1, count_alloc_calls(*module->getFunction("phi")));
  EXPECT_EQ((size_t)0, count_alloc_calls(*module->getFunction("g")));
}

// A callee that captures only the address of its argument, as a callee with a
// store check does, keeps the caller's object on the heap. @g is the control:
// a callee that captures nothing allows the move.
TEST_F(CodegenOptimisationTest, HeapToStackKeepsObjectWithCapturedAddress)
{
  const char* ir =
    "declare ptr @pony_ctx()\n"
    "declare noalias ptr @pony_alloc_small(ptr, i32)\n"
    "declare void @callee(ptr captures(address))\n"
    "declare void @other(ptr captures(none))\n"
    "define void @f(ptr %v) {\n"
    "entry:\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  call void @callee(ptr %p)\n"
    "  store ptr %v, ptr %p\n"
    "  ret void\n"
    "}\n"
    "define void @g(ptr %v) {\n"
    "entry:\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  call void @other(ptr %p)\n"
    "  store ptr %v, ptr %p\n"
    "  ret void\n"
    "}\n";

  llvm::LLVMContext context;
  llvm::SMDiagnostic err;
  auto module = llvm::parseAssemblyString(ir, err, context);
  ASSERT_NE(nullptr, module.get()) << err.getMessage().str();

  run_heap_to_stack_on(*module);

  EXPECT_EQ((size_t)1, count_alloc_calls(*module->getFunction("f")));
  EXPECT_EQ((size_t)0, count_alloc_calls(*module->getFunction("g")));
}

// A call that only reads memory can still return a result that depends on the
// address, as digestof and an identity comparison do. That keeps the object on
// the heap.
TEST_F(CodegenOptimisationTest, HeapToStackReadOnlyCallThatUsesAnAddress)
{
  static const struct { const char* callee; bool on_heap; } cases[] =
  {
    {"declare i64 @callee(ptr captures(address)) memory(none)", true},
    {"declare i1 @callee(ptr captures(address)) memory(read)", true},
    {"declare double @callee(ptr captures(address)) memory(read)", true},
    {"declare i64 @callee(ptr captures(ret: address)) memory(none)", true},
    {"declare i64 @callee(ptr) memory(read)", true},
    {"define i64 @callee(ptr %p) noinline memory(none) {\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  ret i64 %i\n"
      "}", true},

    {"declare i1 @callee(ptr captures(address_is_null)) memory(none)", false},
    {"declare i64 @callee(ptr captures(none)) memory(read)", false},
    // It has no result that could depend on the address.
    {"declare void @callee(ptr captures(address)) memory(read)", false},
    // It has no capture attribute, but its body only reads a field.
    {"define i64 @callee(ptr %p) noinline memory(read) {\n"
      "  %n = load i64, ptr %p\n"
      "  ret i64 %n\n"
      "}", false}
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.callee);
    std::string callee = c.callee;
    size_t type_at = callee.find(' ') + 1;
    std::string type = callee.substr(type_at,
      callee.find(' ', type_at) - type_at);
    std::string ir = callee + "\n"
      "declare ptr @pony_ctx()\n"
      "declare noalias ptr @pony_alloc_small(ptr, i32)\n"
      "define " + type + " @f(i64 %v) {\n"
      "  %c = call ptr @pony_ctx()\n"
      "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
      "  store i64 %v, ptr %p\n" +
      ((type == "void") ?
        "  call void @callee(ptr %p)\n  ret void\n}\n" :
        "  %r = call " + type + " @callee(ptr %p)\n  ret " + type +
          " %r\n}\n");

    llvm::LLVMContext context;
    llvm::SMDiagnostic err;
    auto module = llvm::parseAssemblyString(ir, err, context);
    ASSERT_NE(nullptr, module.get()) << err.getMessage().str();

    run_heap_to_stack_on(*module);

    EXPECT_EQ((size_t)(c.on_heap ? 1 : 0),
      count_alloc_calls(*module->getFunction("f")));
  }
}

// Once the body of ponyint_gc_native_store is inlined, the check uses the
// address as an integer, and that use must keep the object on the heap.
TEST_F(CodegenOptimisationTest, HeapToStackKeepsObjectWithAddressUsedAsInteger)
{
  const char* ir =
    "declare ptr @pony_ctx()\n"
    "declare noalias ptr @pony_alloc_small(ptr, i32)\n"
    "declare void @use(i64)\n"
    "define void @f(ptr %v) {\n"
    "entry:\n"
    "  %c = call ptr @pony_ctx()\n"
    "  %p = call ptr @pony_alloc_small(ptr %c, i32 0)\n"
    "  %i = ptrtoint ptr %p to i64\n"
    "  call void @use(i64 %i)\n"
    "  store ptr %v, ptr %p\n"
    "  ret void\n"
    "}\n";

  llvm::LLVMContext context;
  llvm::SMDiagnostic err;
  auto module = llvm::parseAssemblyString(ir, err, context);
  ASSERT_NE(nullptr, module.get()) << err.getMessage().str();

  run_heap_to_stack_on(*module);

  EXPECT_EQ((size_t)1, count_alloc_calls(*module->getFunction("f")));
}

// The rule for removing a store check, on functions built by hand: the
// address must lead back to a heap allocation call through inbounds GEPs
// only. A Pointer store uses the same check, so the rule covers it too.
TEST_F(CodegenOptimisationTest, StoreCheckRemovedOnlyForProvenNewObjects)
{
  opt.release = true;
  TEST_COMPILE("actor Main\n  new create(env: Env) => None");
  auto* module = llvm::unwrap(compile->module);
  auto& context = module->getContext();
  auto* check = module->getFunction("ponyint_gc_native_store");
  ASSERT_NE(nullptr, check);
  auto* ptr = llvm::PointerType::getUnqual(context);
  auto* i8 = llvm::Type::getInt8Ty(context);

  // How the checked address is made from the allocations a and b.
  enum class Address
  {
    Object, InboundsField, NestedInboundsField, PlainGep, Select, Argument,
    SelectArgument, PhiArgument
  };

  // Adds a function that calls the allocator twice with the function's own
  // arguments, and checks and stores to an address made from the results.
  auto add = [&](const std::string& name, const char* allocator,
    Address address)
  {
    auto* alloc = module->getFunction(allocator);
    EXPECT_NE(nullptr, alloc) << allocator;
    if(alloc == nullptr)
      return;
    std::vector<llvm::Type*> params(alloc->getFunctionType()->params());
    params.push_back(ptr);
    params.push_back(llvm::Type::getInt1Ty(context));
    params.push_back(llvm::Type::getInt64Ty(context));
    auto* function = llvm::Function::Create(
      llvm::FunctionType::get(llvm::Type::getVoidTy(context), params, false),
      llvm::GlobalValue::ExternalLinkage, name, module);
    llvm::IRBuilder<> builder(
      llvm::BasicBlock::Create(context, "entry", function));
    std::vector<llvm::Value*> args;
    for(unsigned i = 0; i < alloc->arg_size(); i++)
      args.push_back(function->getArg(i));
    auto* value = function->getArg(alloc->arg_size());
    auto* choice = function->getArg(alloc->arg_size() + 1);
    auto* index = function->getArg(alloc->arg_size() + 2);
    llvm::Value* a = builder.CreateCall(alloc, args);
    llvm::Value* b = builder.CreateCall(alloc, args);
    llvm::Value* dest = a;
    switch(address)
    {
      case Address::Object:
        break;
      case Address::InboundsField:
        dest = builder.CreateConstInBoundsGEP1_32(i8, a, 8);
        break;
      case Address::NestedInboundsField:
        // The inner index is not a constant, so that the two GEPs stay two.
        dest = builder.CreateConstInBoundsGEP1_32(i8,
          builder.CreateInBoundsGEP(ptr, a, {index}), 8);
        break;
      case Address::PlainGep:
        dest = builder.CreateConstGEP1_32(i8, a, 8);
        break;
      case Address::Select:
        dest = builder.CreateConstInBoundsGEP1_32(i8,
          builder.CreateSelect(choice, a, b), 8);
        break;
      case Address::Argument:
        dest = value;
        break;
      case Address::SelectArgument:
        dest = builder.CreateSelect(choice, a, value);
        break;
      case Address::PhiArgument:
      {
        auto* entry = builder.GetInsertBlock();
        auto* other = llvm::BasicBlock::Create(context, "other", function);
        auto* join = llvm::BasicBlock::Create(context, "join", function);
        builder.CreateCondBr(choice, other, join);
        builder.SetInsertPoint(other);
        builder.CreateBr(join);
        builder.SetInsertPoint(join);
        auto* phi = builder.CreatePHI(ptr, 2);
        phi->addIncoming(a, entry);
        phi->addIncoming(value, other);
        dest = phi;
        break;
      }
    }
    builder.CreateCall(check, {dest});
    builder.CreateStore(value, dest);
    // Keep both objects in use.
    builder.CreateStore(b, value);
    builder.CreateRetVoid();
  };

  const char* const heap_allocators[] = {
    "pony_alloc", "pony_alloc_small", "pony_alloc_large",
    "pony_alloc_small_shared_start", "pony_alloc_large_shared_start",
    "pony_alloc_final", "pony_alloc_small_final", "pony_alloc_large_final"};
  for(const char* allocator : heap_allocators)
    add(std::string("field_of_") + allocator, allocator,
      Address::InboundsField);
  add("object", "pony_alloc", Address::Object);
  add("nested_field", "pony_alloc", Address::NestedInboundsField);
  add("plain_gep", "pony_alloc", Address::PlainGep);
  add("select", "pony_alloc", Address::Select);
  add("argument", "pony_alloc", Address::Argument);
  add("select_argument", "pony_alloc", Address::SelectArgument);
  add("phi_argument", "pony_alloc", Address::PhiArgument);
  // A message and an actor are pool memory, not heap memory. pony_realloc is
  // not in the list of heap allocation functions.
  add("message", "pony_alloc_msg", Address::InboundsField);
  add("create", "pony_create", Address::InboundsField);
  add("realloc", "pony_realloc", Address::InboundsField);
  ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  DO(optimise());

  auto checks = [&](const std::string& name)
  {
    auto* function = module->getFunction(name);
    EXPECT_NE(nullptr, function) << name;
    return (function == nullptr) ? 99u : count_store_checks(*function);
  };
  for(const char* allocator : heap_allocators)
    EXPECT_EQ(0u, checks(std::string("field_of_") + allocator)) << allocator;
  EXPECT_EQ(0u, checks("object"));
  EXPECT_EQ(0u, checks("nested_field"));
  EXPECT_EQ(1u, checks("plain_gep"));
  EXPECT_EQ(1u, checks("select"));
  EXPECT_EQ(1u, checks("argument"));
  EXPECT_EQ(1u, checks("select_argument"));
  EXPECT_EQ(1u, checks("phi_argument"));
  EXPECT_EQ(1u, checks("message"));
  EXPECT_EQ(1u, checks("create"));
  EXPECT_EQ(1u, checks("realloc"));
}

// The address of a number is no object, and taking it doesn't stop the actor
// from collecting. So the call in the last argument still collects.
TEST_F(CodegenOptimisationTest, CallCollectsWhileABorrowedAddressIsInUse)
{
  const char* src =
    "use @memcmp[I32](a: Pointer[U64], b: Pointer[U64], n: USize)\n"
    "actor Main\n"
    "  var last: Array[U64] = Array[U64]\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    var x = n\n"
    "    let a = Array[U64]\n"
    "    @memcmp(addressof x, addressof x, churn(n))\n"
    "    last = a\n"
    "  fun ref churn(n: U64): USize =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      last = Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    8";
  TEST_COMPILE(src);
  EXPECT_EQ((std::vector<size_t>{1}), roots_of_calls("Main$tag_run_"));
}

// A C function can write an object reference through the address of a local
// that holds an object, even if it doesn't keep the address.
TEST_F(CodegenOptimisationTest, BorrowedAddressOfAnObjectStopsCollection)
{
  for(const char* value : {"Array[U64]", "(U64(1), Array[U64])"})
  {
    SCOPED_TRACE(value);
    std::string src = std::string(
      "use @memcmp[I32](a: Pointer[None] tag, b: Pointer[None] tag, n: USize)\n"
      "actor Main\n"
      "  new create(env: Env) => run()\n"
      "  be run() =>\n"
      "    var a = ") + value + "\n"
      "    @memcmp(addressof a, addressof a, 8)\n";
    TEST_COMPILE(src.c_str());
    size_t guards = 0;
    size_t calls = 0;
    for(auto* fn : functions_named("Main$tag_run_", ""))
      for(auto& inst : llvm::instructions(*fn))
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(call->getCalledFunction() != nullptr)
          {
            auto name = call->getCalledFunction()->getName();
            guards += name == "ponyint_gc_native_alias";
            if(name == "memcmp")
            {
              calls++;
              EXPECT_LT(0u, guards);
            }
          }
    EXPECT_LT(0u, calls);
  }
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
    if(!fn.getName().contains("Main$tag_run"))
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
  EXPECT_TRUE(names_are_dropped());
  EXPECT_EQ((std::vector<unsigned>{0, 0}), comparisons);
  ASSERT_EQ(1u, escapes.size());
  EXPECT_GT(escapes[0], 0u);
}

// Each case calls one C function or LLVM intrinsic. `stops` is whether the
// actor has to stop collecting during its behaviors.
TEST_F(CodegenOptimisationTest, OnlyCallsThatCanKeepAPointerStopCollection)
{
  const char* on_linux = "x86_64-unknown-linux-gnu";
  const char* on_macos = "arm64-apple-macosx";
  const char* on_windows = "x86_64-pc-windows-msvc";
  const char* on_freebsd = "x86_64-unknown-freebsd";
  const char* cycles = "@\"llvm.readcyclecounter\"[U64]()";
  const char* add =
    "@\"llvm.sadd.with.overflow.i32\"[(I32, Bool)](a: I32, b: I32)";
  const char* times = "@gettimeofday[I32](t: Pointer[(I64, I64)], z: USize)";
  const char* filetime =
    "@GetSystemTimeAsFileTime[None](t: Pointer[(U32, U32)])";
  const char* rights = "@cap_rights_limit[I32](fd: I32, r: Pointer[U64])";
  const char* to_number =
    "@strtod[F64](s: Pointer[U8] tag, end': Pointer[Pointer[U8]])";
  struct
  {
    const char* triple;
    const char* declaration;
    const char* call;
    bool stops;
  } cases[] = {
    {on_linux, cycles, "@\"llvm.readcyclecounter\"()", false},
    {on_linux, "@\"llvm.x86.rdtsc\"[U64]()", "@\"llvm.x86.rdtsc\"()", false},
    {on_linux, add, "@\"llvm.sadd.with.overflow.i32\"(1, 2)", false},
    // LLVM declares that this one accesses memory.
    {on_linux, "@\"llvm.x86.rdrand.64\"[(U64, I32)]()",
      "@\"llvm.x86.rdrand.64\"()", true},
    {on_linux, times, "@gettimeofday(addressof pair, 0)", false},
    {on_macos, times, "@gettimeofday(addressof pair, 0)", false},
    {on_windows, times, "@gettimeofday(addressof pair, 0)", true},
    {on_windows, filetime, "@GetSystemTimeAsFileTime(addressof small)", false},
    {on_linux, filetime, "@GetSystemTimeAsFileTime(addressof small)", true},
    {on_freebsd, rights, "@cap_rights_limit(1, addressof field)", false},
    {on_linux, rights, "@cap_rights_limit(1, addressof field)", true},
    // `strtod` can write a pointer to the string to `end'`. That argument is
    // null here, because the address of a local that holds a pointer stops the
    // actor for any function.
    {on_linux, to_number, "@strtod(pointer, Pointer[Pointer[U8]])", true},
    {on_linux, "@pony_exitcode[None](code: I32)", "@pony_exitcode(1)", false},
    {on_linux, "@unlisted[None]()", "@unlisted()", true}
  };
  for(auto& test : cases)
  {
    SCOPED_TRACE(std::string(test.triple) + " " + test.declaration);
    codegen_pass_cleanup(&opt);
    opt.triple = const_cast<char*>(test.triple);
    ASSERT_TRUE(codegen_pass_init(&opt));
    std::string src = std::string("use ") + test.declaration + "\n"
      "type Pair is (I64, I64)\n"
      "actor Main\n"
      "  var field: U64 = 0\n"
      "  new create(env: Env) => run()\n"
      "  be run() =>\n"
      "    var pair: Pair = (0, 0)\n"
      "    var small: (U32, U32) = (0, 0)\n"
      "    var pointer = Pointer[U8]\n"
      "    " + test.call + "\n";
    TEST_COMPILE(src.c_str());
    bool stops = false;
    for(auto* fn : functions_named("Main$tag_run_", ""))
      for(auto& inst : llvm::instructions(*fn))
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          stops |= call->getCalledFunction() != nullptr &&
            call->getCalledFunction()->getName() == "ponyint_gc_native_alias";
    EXPECT_EQ(test.stops, stops);
  }
}

// A trace of a raw pointer keeps the memory that it points at, but finds no
// reference in that memory.
TEST_F(CodegenOptimisationTest, OnlyAPointerToPlainDataIsARoot)
{
  struct
  {
    const char* element;
    bool plain;
  } cases[] = {
    {"U8", true},
    {"(U32, F64)", true},
    {"Handle", true},
    {"Amount", true},
    {"None", false},
    {"Nothing", false},
    {"Array[U64]", false},
    {"(U8, Array[U64])", false},
    {"Pointer[U8]", false},
    {"Pair", false},
    {"(U8 | None)", false},
    {"Main", false}
  };
  for(auto& test : cases)
  {
    SCOPED_TRACE(test.element);
    std::string src = std::string(
      "type Amount is U16\n"
      "type Nothing is None\n"
      "type Raw is Pointer[") + test.element + "] tag\n"
      "primitive Handle\n"
      "struct Pair\n"
      "actor Main\n"
      "  var last: Array[U64] = Array[U64]\n"
      "  var kept: Raw = Pointer[" + test.element + "]\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) =>\n"
      "    let p = make(n)\n"
      "    churn(n)\n"
      "    kept = p\n"
      "  fun make(n: U64): Raw => kept\n"
      "  fun ref churn(n: U64) =>\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      last = Array[U64]\n"
      "      i = i + 1\n"
      "    end";
    TEST_COMPILE(src.c_str());
    // `this` is an actor, which isn't a root.
    EXPECT_EQ(test.plain ? (std::vector<size_t>{1}) : std::vector<size_t>{},
      roots_of_calls("Main$tag_run_"));
    bool stops = false;
    for(auto* fn : functions_named("Main$tag_run_", ""))
      for(auto& inst : llvm::instructions(*fn))
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          stops |= call->getCalledFunction() != nullptr &&
            call->getCalledFunction()->getName() == "ponyint_gc_native_alias";
    EXPECT_EQ(!test.plain, stops);
  }
}

TEST_F(CodegenOptimisationTest, OnlyAGenericPointerToPlainDataIsARoot)
{
  struct
  {
    const char* element;
    const char* holder;
    bool plain;
  } cases[] = {
    {"U8", "Holder_U8_val", true},
    {"Array[U64]", "Holder_Array_U64_val_ref", false},
    {"None", "Holder_None_val", false}
  };
  for(auto& test : cases)
  for(std::string element : {"A", "this->A", "this->Alias"})
  {
    SCOPED_TRACE(std::string(test.element) + " as " + element);
    std::string src = std::string("type Alias is ") + test.element + "\n"
      "class Holder[A]\n"
      "  var last: Array[U64] = Array[U64]\n"
      "  new create() => None\n"
      "  fun ref run(n: U64) =>\n"
      "    let p = make()\n"
      "    churn(n)\n"
      "    use_it(p)\n"
      "  fun make(): Pointer[" + element + "] => Pointer[" + element + "]\n"
      "  fun use_it(p: Pointer[" + element + "]) => None\n"
      "  fun ref churn(n: U64) =>\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      last = Array[U64]\n"
      "      i = i + 1\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) => Holder[" + test.element + "].run(n)\n";
    TEST_COMPILE(src.c_str());
    std::string run = std::string(test.holder) + "$ref_run_";
    ASSERT_FALSE(functions_named(run.c_str(), "").empty());
    // `this` and `p`.
    EXPECT_EQ(test.plain ? (std::vector<size_t>{2}) : std::vector<size_t>{},
      roots_of_calls(run.c_str()));
    bool stops = false;
    for(auto* fn : functions_named(run.c_str(), ""))
      for(auto& inst : llvm::instructions(*fn))
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          stops |= call->getCalledFunction() != nullptr &&
            call->getCalledFunction()->getName() == "ponyint_gc_native_alias";
    EXPECT_EQ(!test.plain, stops);
  }
}

// ponyint_o_cloexec only returns a number, so it can't keep a pointer. A
// native-alias guard before the call would turn off collection in the middle
// of behaviors for the calling actor for the rest of the actor's life.
TEST_F(CodegenOptimisationTest, CloexecFlagCallHasNoNativeAliasGuard)
{
  const char* src =
    "use @ponyint_o_cloexec[I32]()\n"
    "use @escape[None](a: Pointer[U32])\n"
    "actor Main\n"
    "  var field: I32 = 0\n"
    "  new create(env: Env) => run()\n"
    "  be run() =>\n"
    "    var local: U32 = 0\n"
    "    field = @ponyint_o_cloexec()\n"
    "    @escape(addressof local)\n";
  TEST_COMPILE(src);
  unsigned guards = 0;
  std::vector<unsigned> cloexecs;
  std::vector<unsigned> escapes;
  for(auto& fn : *llvm::unwrap(compile->module))
  {
    if(!fn.getName().contains("Main$tag_run"))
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
        if(name == "ponyint_o_cloexec")
        {
          cloexecs.push_back(guards);
          guards = 0;
        }
        if(name == "escape")
          escapes.push_back(guards);
      }
  }
  EXPECT_EQ((std::vector<unsigned>{0}), cloexecs);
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

TEST_F(CodegenOptimisationTest, MemoryEffectMacrosMatchLLVMLocations)
{
  auto effects = [](llvm::IRMemLocation location, llvm::ModRefInfo info)
  {
    return llvm::MemoryEffects(location, info).toIntValue();
  };

  EXPECT_EQ(llvm::MemoryEffects::none().toIntValue(), LLVM_MEMORYEFFECTS_NONE);
  EXPECT_EQ(effects(llvm::IRMemLocation::ArgMem, llvm::ModRefInfo::Ref),
    LLVM_MEMORYEFFECTS_ARG(LLVM_MEMORYEFFECTS_READ));
  EXPECT_EQ(effects(llvm::IRMemLocation::ArgMem, llvm::ModRefInfo::Mod),
    LLVM_MEMORYEFFECTS_ARG(LLVM_MEMORYEFFECTS_WRITE));
  EXPECT_EQ(
    effects(llvm::IRMemLocation::InaccessibleMem, llvm::ModRefInfo::ModRef),
    LLVM_MEMORYEFFECTS_INACCESSIBLEMEM(LLVM_MEMORYEFFECTS_READWRITE));
  EXPECT_EQ(
    effects(llvm::IRMemLocation::InaccessibleMem, llvm::ModRefInfo::ModRef),
    LLVM_MEMORYEFFECTS_INACCESSIBLEMEM(LLVM_MEMORYEFFECTS_READ |
      LLVM_MEMORYEFFECTS_WRITE));
  EXPECT_EQ(effects(llvm::IRMemLocation::Other, llvm::ModRefInfo::ModRef),
    LLVM_MEMORYEFFECTS_OTHER(LLVM_MEMORYEFFECTS_READWRITE));
  EXPECT_EQ(effects(llvm::IRMemLocation::Other, llvm::ModRefInfo::ModRef),
    LLVM_MEMORYEFFECTS_OTHER(LLVM_MEMORYEFFECTS_READ |
      LLVM_MEMORYEFFECTS_WRITE));
}

TEST_F(CodegenOptimisationTest,
  RuntimeDeclarationsAllowReadsAndWritesOfOtherMemory)
{
  // A declaration whose memory attribute leaves out reads or writes of LLVM's
  // `other` location must be on this list, and check_narrow must give its
  // exact memory effects. The reason for each narrow attribute is at its
  // declaration.
  const std::set<std::string> narrow = {"pony_gc_send", "pony_gc_recv",
    "ponyint_become", "ponyint_gc_actor", "ponyint_gc_has_stack", "pony_chain",
    "memcmp", "pony_ctx"};
  auto is_runtime = [](const std::string& name)
  {
    return (name.rfind("pony_", 0) == 0) || (name.rfind("ponyint_", 0) == 0);
  };

  // optimise() can add attributes to libc declarations such as memcmp, and
  // can declare libc functions such as bcmp. Those attributes are LLVM's
  // claims, not ponyc's, so the walk after optimise() checks only runtime
  // declarations.
  enum class Walk { before_optimise, after_optimise };
  auto check_declarations = [&](llvm::Module& module, Walk walk)
  {
    for(auto& function : module)
    {
      std::string name = function.getName().str();
      if(!function.isDeclaration() || function.isIntrinsic() ||
        (narrow.count(name) > 0) ||
        ((walk == Walk::after_optimise) && !is_runtime(name)))
        continue;
      auto other =
        function.getMemoryEffects().getModRef(llvm::IRMemLocation::Other);
      EXPECT_TRUE(llvm::isModSet(other)) << name;
      EXPECT_TRUE(llvm::isRefSet(other)) << name;
    }
  };

  auto expect_effects = [](llvm::Module& module, const char* name,
    llvm::MemoryEffects expected)
  {
    auto* function = module.getFunction(name);
    if(function == nullptr)
      return;
    EXPECT_EQ(expected.toIntValue(), function->getMemoryEffects().toIntValue())
      << name;
  };

  auto check_narrow = [&](llvm::Module& module)
  {
    auto arg_or_inaccessible = llvm::MemoryEffects::inaccessibleOrArgMemOnly();
    expect_effects(module, "pony_gc_send", arg_or_inaccessible);
    expect_effects(module, "pony_gc_recv", arg_or_inaccessible);
    expect_effects(module, "ponyint_become", arg_or_inaccessible);
    expect_effects(module, "ponyint_gc_actor",
      llvm::MemoryEffects::argMemOnly(llvm::ModRefInfo::Ref));
    expect_effects(module, "ponyint_gc_has_stack",
      llvm::MemoryEffects::argMemOnly(llvm::ModRefInfo::Ref));
    expect_effects(module, "pony_chain", llvm::MemoryEffects::argMemOnly());
    expect_effects(module, "pony_ctx", llvm::MemoryEffects::none());
    for(const char* name : {"ponyint_gc_actor", "ponyint_gc_has_stack",
      "pony_ctx"})
    {
      auto* fn = module.getFunction(name);
      if(fn == nullptr)
        continue;
      EXPECT_TRUE(fn->doesNotThrow()) << name;
      EXPECT_TRUE(fn->willReturn()) << name;
    }
  };

  // Each of these functions except pony_get_exitcode writes memory that is
  // neither argument memory nor inaccessible memory, such as the running
  // actor's heap through ctx->current, or runtime globals. pony_get_exitcode
  // reads a global with an acquire load, which orders other memory accesses.
  // A narrower memory attribute needs a reason at its block in
  // codegen_set_runtime_attrs and an entry in `narrow`, so these declarations
  // must have no memory attribute.
  const char* unknown[] = {"pony_alloc", "pony_alloc_small", "pony_alloc_large",
    "pony_realloc", "pony_alloc_final", "pony_alloc_small_final",
    "pony_alloc_large_final", "pony_alloc_small_shared_start",
    "pony_alloc_large_shared_start", "pony_alloc_msg", "pony_create",
    "ponyint_destroy", "pony_sendv", "pony_sendv_single", "pony_trace",
    "pony_traceknown", "pony_traceunknown", "pony_traceknown_routed",
    "pony_traceunknown_routed", "pony_send_done", "pony_recv_done", "pony_init",
    "pony_start", "pony_get_exitcode"};
  auto check_unknown = [&](llvm::Module& module)
  {
    for(const char* name : unknown)
      expect_effects(module, name, llvm::MemoryEffects::unknown());
  };

  // Consecutive sends of traced arguments make the optimiser declare
  // pony_chain and pony_send_next.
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

  // expect_effects skips a missing function, so the test first asserts that
  // each function that it checks is declared.
  auto expect_declared = [&](llvm::Module& module,
    std::initializer_list<const char*> names)
  {
    for(const char* name : unknown)
      ASSERT_NE(nullptr, module.getFunction(name)) << name;
    for(const char* name : names)
      ASSERT_NE(nullptr, module.getFunction(name)) << name;
  };

  TEST_COMPILE(src);
  auto* module = llvm::unwrap(compile->module);
  DO(expect_declared(*module, {"pony_gc_send", "pony_gc_recv",
    "ponyint_become", "ponyint_gc_actor", "memcmp", "pony_ctx"}));

  check_declarations(*module, Walk::before_optimise);
  check_unknown(*module);
  check_narrow(*module);
  expect_effects(*module, "memcmp", llvm::MemoryEffects::argMemOnly(
    llvm::ModRefInfo::Ref));

  DO(optimise());
  DO(expect_declared(*module, {"pony_gc_send", "pony_gc_recv",
    "ponyint_become", "ponyint_gc_actor", "pony_chain", "pony_ctx",
    "pony_send_next"}));
  check_declarations(*module, Walk::after_optimise);
  check_unknown(*module);
  check_narrow(*module);
}

TEST_F(CodegenOptimisationTest, RuntimeMemoryAttributesCoverTheRuntimeCode)
{
#if !PONY_RUNTIME_BITCODE
  GTEST_SKIP() << "this build makes no runtime bitcode";
#elif defined(PONY_SANITIZER)
  GTEST_SKIP() << "a sanitizer adds calls to the runtime bitcode";
#else
  // The memory attribute that ponyc gives a runtime function must allow
  // everything that the function does, or LLVM can move or remove a call that
  // it must keep. The test compares each one with what LLVM infers from the
  // runtime's code. It doesn't check the attributes of parameters: LLVM infers
  // no readnone for a pointer that a function only stores.
  opt.release = true;

  // Consecutive sends of traced arguments make the optimiser declare
  // pony_chain.
  const char* src =
    "actor Sink\n"
    "  be take(s: String) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s = Sink\n"
    "    s.take(\"aa\")\n"
    "    s.take(\"bbb\")\n"
    "    s.take(\"cccc\")";
  TEST_COMPILE(src);
  DO(optimise());
  auto* program = llvm::unwrap(compile->module);

  llvm::LLVMContext context;
  llvm::SMDiagnostic diagnostic;
  auto runtime = llvm::parseIRFile(PONY_RUNTIME_BITCODE_PATH, diagnostic,
    context);
  ASSERT_NE(nullptr, runtime) << PONY_RUNTIME_BITCODE_PATH << ": "
    << diagnostic.getMessage().str();

  // What a failed assertion does isn't counted. The comment above
  // codegen_set_runtime_attrs gives the reason.
  if(auto* fail = runtime->getFunction("ponyint_assert_fail"))
  {
    fail->deleteBody();
    fail->setDoesNotAccessMemory();
  }

  run_function_attrs_on(*runtime);

  std::set<std::string> compared;
  for(auto& declaration : *program)
  {
    std::string name = declaration.getName().str();
    auto claimed = declaration.getMemoryEffects();
    auto* definition = runtime->getFunction(name);
    if(!declaration.isDeclaration() || (definition == nullptr) ||
      definition->isDeclaration() ||
      (claimed == llvm::MemoryEffects::unknown()))
      continue;

    compared.insert(name);
    auto inferred = definition->getMemoryEffects();
    std::string effects;
    llvm::raw_string_ostream(effects) << "claimed " << claimed <<
      ", inferred " << inferred;

    if(name != "pony_ctx")
    {
      EXPECT_TRUE((claimed | inferred) == claimed) << name << ": " << effects;
      continue;
    }

    // The attribute of pony_ctx leaves out its read of this_scheduler. The
    // comment in codegen_set_runtime_attrs says why that's safe.
    EXPECT_TRUE(inferred.onlyReadsMemory()) << name << ": " << effects;
    for(auto& inst : llvm::instructions(*definition))
    {
      if(!inst.mayReadFromMemory())
        continue;
      auto* load = llvm::dyn_cast<llvm::LoadInst>(&inst);
      ASSERT_NE(nullptr, load) << "pony_ctx reads memory without a load";
      EXPECT_EQ("this_scheduler", llvm::getUnderlyingObject(
        load->getPointerOperand())->getName().str());
    }
  }

  // The loop skips a function that isn't declared, has no memory attribute, or
  // has no definition in the runtime. This fails if it skipped one of these.
  EXPECT_EQ((std::set<std::string>{"pony_chain", "pony_ctx", "pony_gc_recv",
    "pony_gc_send", "ponyint_become", "ponyint_gc_actor",
    "ponyint_gc_has_stack"}), compared);
#endif
}

TEST_F(CodegenOptimisationTest, ArrayLiteralHasNoGrowPath)
{
  // Array.create stores the array's fields after the allocation. After LTO,
  // LLVM then folds the capacity check at each push of the literal and
  // removes the code that grows the array.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run()\n"
    "  be run() =>\n"
    "    DoNotOptimise[Array[U64]]([as U64: 1; 2; 3; 4; 5; 6; 7; 8])";
  DO(expect_no_grow_path(src));
}

TEST_F(CodegenOptimisationTest, StringPushChainHasNoGrowPath)
{
  // String.create stores the string's fields after the allocation. After LTO,
  // LLVM then folds the capacity check at each push and removes the code that
  // grows the string.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run()\n"
    "  be run() =>\n"
    "    DoNotOptimise[String ref](\n"
    "      String .> push('a') .> push('b') .> push('c') .> push('d'))";
  DO(expect_no_grow_path(src));
}

TEST_F(CodegenOptimisationTest, DoNotOptimiseObserveKeepsEachStore)
{
  // observe() must keep each store to an object that apply marks, also a store
  // that a later store to the same field overwrites.
  const char* src =
    "class Cell\n"
    "  var x: U64 = 0\n"

    "actor Main\n"
    "  new create(env: Env) => run(env.args.size().u64())\n"
    "  be run(n: U64) =>\n"
    "    let cell: Cell ref = Cell\n"
    "    DoNotOptimise[Cell](cell)\n"
    "    cell.x = n + 7\n"
    "    DoNotOptimise.observe()\n"
    "    cell.x = n + 9\n"
    "    DoNotOptimise.observe()";

  set_builtin(nullptr);
  auto inspect = [](llvm::Module& module, Lto lto)
  {
    std::set<uint64_t> stored;
    for(auto& function : module)
    {
      if(!function.getName().starts_with("Main$"))
        continue;
      for(auto& block : function)
        for(auto& inst : block)
          if(auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst))
          {
            auto* add =
              llvm::dyn_cast<llvm::BinaryOperator>(store->getValueOperand());
            if((add == nullptr) || (add->getOpcode() != llvm::Instruction::Add))
              continue;
            if(auto* k = llvm::dyn_cast<llvm::ConstantInt>(add->getOperand(1)))
              stored.insert(k->getZExtValue());
          }
    }
    EXPECT_EQ(1u, stored.count(7));
    EXPECT_EQ(1u, stored.count(9));
  };
  DO(post_link(src, inspect, RootCopies::made, Modules::all));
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
  EXPECT_FALSE(has_copy("Main$ref_loopfree_"));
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
  EXPECT_EQ(0u, polls_in("Main$tag_run", ""));
}

TEST_F(CodegenOptimisationTest, UnreachedRepeatConditionKeepsPolls)
{
  // COND can't run, so each method has the polls that it has with `true`.
  struct {const char* method; const char* suffix; const char* condition;
    const char* src;} const programs[] =
  {
    // A consume: s is still a root after the loop.
    {"Main$tag_run", "", "(let q: C iso = consume s; true)",
      "  be run(n: U64) =>\n"
      "    let s: C iso = recover C end\n"
      "    repeat break until COND end\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      Array[U64]\n"
      "      i = i + 1\n"
      "    end\n"
      "    keep(consume s)\n"},
    // A declaration in the condition of an `if`
    {"Main$tag_run", "", "(let q: U64 = n; q == 1)",
      "  be run(n: U64) =>\n"
      "    if (repeat break true until COND end) then\n"
      "      var i: U64 = 0\n"
      "      while i < n do\n"
      "        Array[U64]\n"
      "        i = i + 1\n"
      "      end\n"
      "    end\n"},
    // A return of something else in a method that always returns `this`
    {"Down$ref_go_", ".gc", "if n == 3 then return other else true end",
      "  be run(n: U64) => Down.go(n, Down)\n"
      "class Down\n"
      "  fun ref go(n: U64, other: Down): Down =>\n"
      "    Array[U64]\n"
      "    repeat break until COND end\n"
      "    if n == 0 then return this end\n"
      "    go(n - 1, other)\n"
      "    this\n"}
  };

  for(auto& program : programs)
  {
    SCOPED_TRACE(program.condition);
    size_t polls[2];

    for(size_t i = 0; i < 2; i++)
    {
      std::string src = std::string("class C\nactor Main\n"
        "  new create(env: Env) => run(3)\n"
        "  be keep(s: C iso) => None\n") + program.src;
      src.replace(src.find("COND"), 4,
        (i == 0) ? "true" : program.condition);

      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());
      polls[i] = polls_in(program.method, program.suffix);
    }

    EXPECT_LT(0u, polls[0]);
    EXPECT_EQ(polls[0], polls[1]);
  }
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
  EXPECT_FALSE(has_copy("Main$ref_loopfree_"));
  EXPECT_EQ(1u, polls_in("Main$tag_run", ""));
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
  EXPECT_TRUE(has_copy("Main$ref_filler_"));
  EXPECT_EQ(1u, polls_in("Main$ref_filler_", ".gc"));
  EXPECT_FALSE(polls_at_entry("Main$ref_filler_"));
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
  EXPECT_TRUE(has_copy("Main$ref_outer_"));
  EXPECT_TRUE(has_copy("Main$ref_filler_"));
  EXPECT_EQ(0u, polls_in("Main$ref_outer_", ".gc"));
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
  EXPECT_TRUE(polls_at_entry("Main$ref_descend_"));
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
  EXPECT_TRUE(polls_at_entry("Main$ref_even_"));
  EXPECT_TRUE(polls_at_entry("Main$ref_odd_"));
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
  EXPECT_TRUE(polls_at_entry("Main$ref_hub_"));
  EXPECT_TRUE(polls_at_entry("Main$ref_left_"));
  EXPECT_TRUE(polls_at_entry("Main$ref_right_"));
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
  EXPECT_TRUE(polls_at_entry("Main$ref_branch_"));
  EXPECT_TRUE(polls_at_entry("Main$ref_back_"));
}

TEST_F(CodegenOptimisationTest, ChainedCallMakesCallerCollect)
{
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
  EXPECT_TRUE(has_copy("Main$ref_chainer_"));
  auto copies = functions_named("Main$ref_chainer_", ".gc");
  ASSERT_EQ(1u, copies.size());
  EXPECT_EQ(1u, calls_to_copies(copies[0], "Counter$ref_filler_"));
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
  EXPECT_TRUE(has_copy("Main$ref_through_"));
  EXPECT_TRUE(has_copy("Scanner$ref_scan"));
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
  EXPECT_TRUE(has_copy("$ref_visit_"));
  EXPECT_TRUE(has_copy("Scanner$ref_scan_"));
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
  EXPECT_TRUE(has_copy("Main$ref_through_"));
  EXPECT_FALSE(functions_named("$ref_spin_", ".gc.dispatch").empty());
  EXPECT_TRUE(has_copy("First$ref_spin"));
  EXPECT_TRUE(has_copy("Second$ref_spin"));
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
  EXPECT_FALSE(functions_named("$ref_step_", ".gc.dispatch").empty());
  EXPECT_TRUE(has_copy("Looper$ref_step"));
  EXPECT_TRUE(has_copy("Looper$ref_filler"));
  EXPECT_FALSE(has_copy("Plain$ref_step"));
}

// RemoveIdlePolls keeps the polls of a copy that makes a call through a vtable.
TEST_F(CodegenOptimisationTest, DispatchCallsAFewKnownSubtypesDirectly)
{
  const std::string plain = "  fun box step(n: U64): U64 => n\n";
  const std::string loop =
    "  fun box step(n: U64): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n";
  struct
  {
    const char* description;
    std::string others;
    const char* other;
    size_t collecting;
    size_t direct;
    size_t indirect;
  } const programs[] = {
    {"two classes", "class Plain\n" + plain, "Plain", 1, 1, 0},
    {"four classes", "class Plain\n" + plain + "class B\n" + plain +
      "primitive C\n" + plain,
      "if n > 5 then Plain elseif n > 4 then B else C end", 1, 3, 0},
    {"five classes", "class Plain\n" + plain + "class B\n" + plain +
      "class C\n" + plain + "class D\n" + plain,
      "if n > 5 then Plain elseif n > 4 then B elseif n > 3 then C else D end",
      1, 0, 1},
    // Each of them has a copy.
    {"five classes that loop", "class B\n" + loop + "class C\n" + loop +
      "class D\n" + loop + "class E\n" + loop,
      "if n > 5 then B elseif n > 4 then C elseif n > 3 then D else E end",
      5, 0, 1}};
  for(const auto& program : programs)
  {
    SCOPED_TRACE(program.description);
    std::string src =
      "actor Main\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) =>\n"
      "    let s: Stepper box = if n > 1 then Looper else " +
      std::string(program.other) + " end\n"
      "    s.step(n)\n"
      "interface Stepper\n"
      "  fun box step(n: U64): U64\n"
      "class Looper\n" + loop + program.others;
    TEST_COMPILE(src.c_str());
    auto dispatches = functions_named("_step_", ".gc.dispatch");
    ASSERT_EQ(1u, dispatches.size());
    std::set<llvm::Function*> collecting;
    std::set<llvm::Function*> direct;
    size_t indirect = 0;
    for(auto& inst : llvm::instructions(*dispatches[0]))
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if(call == nullptr)
        continue;
      if(call->isIndirectCall())
        indirect++;
      else if(call->getCalledFunction()->getName().ends_with(".gc"))
        collecting.insert(call->getCalledFunction());
      else if(call->getCalledFunction()->getName().contains("_step_"))
        direct.insert(call->getCalledFunction());
    }
    EXPECT_EQ(program.collecting, collecting.size());
    EXPECT_EQ(program.direct, direct.size());
    EXPECT_EQ(program.indirect, indirect);
  }
}

// The vtable of a boxed value has a function that unboxes the receiver.
TEST_F(CodegenOptimisationTest, DispatchToABoxedValueUsesTheVtable)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    let s: Adder box = if n > 1 then Looper else n end\n"
    "    s.add(n)\n"
    "interface Adder\n"
    "  fun box add(n: U64): U64\n"
    "class Looper\n"
    "  fun box add(n: U64): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i";
  TEST_COMPILE(src);
  auto dispatches = functions_named("_add_", ".gc.dispatch");
  ASSERT_EQ(1u, dispatches.size());
  size_t indirect = 0;
  for(auto& inst : llvm::instructions(*dispatches[0]))
  {
    auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
    if(call != nullptr && call->isIndirectCall())
    {
      indirect++;
      // The ordinary method has no parameter for the parent frame.
      EXPECT_EQ(call->arg_size() + 1, dispatches[0]->arg_size());
    }
  }
  EXPECT_EQ(1u, indirect);
}

// A call that runs a forwarding method directly tests for each type and traps
// if there's no match. If no type needs a forwarding method, there's no test
// for the last type.
TEST_F(CodegenOptimisationTest, DirectCallToForwardingMethodTestsEachType)
{
  const std::string own = "  fun box m(a: U8): (U8 | None) => a\n";
  const std::string converts = "  fun box m(a: U8): U8 => a\n";
  struct
  {
    const char* description;
    std::string classes;
    size_t tests;
    size_t direct;
    size_t indirect;
    size_t traps;
  } const programs[] = {
    {"one class, own method", "class A\n" + own, 0, 1, 0, 0},
    {"one class that converts", "class A\n" + converts, 1, 1, 0, 1},
    {"two classes that convert", "class A\n" + converts + "class B\n" +
      converts, 2, 2, 0, 1},
    {"first class converts", "class A\n" + converts + "class B\n" + own, 2, 2,
      0, 1},
    {"last class converts", "class A\n" + own + "class B\n" + converts,
      2, 2, 0, 1},
    {"no class converts", "class A\n" + own + "class B\n" + own, 1, 2, 0, 0},
    {"four classes that convert", "class A\n" + converts + "class B\n" +
      converts + "class C\n" + converts + "class D\n" + converts, 4,
      4, 0, 1},
    {"five classes that convert", "class A\n" + converts + "class B\n" +
      converts + "class C\n" + converts + "class D\n" + converts + "class E\n" +
      converts, 0, 0, 1, 0}};
  for(const auto& program : programs)
  {
    SCOPED_TRACE(program.description);
    std::string src =
      "interface T\n"
      "  fun box m(a: U8): (U8 | None)\n" + program.classes +
      "actor Main\n"
      "  new create(env: Env) =>\n";
    for(size_t i = 0; i < program.direct + (program.indirect * 5); i++)
      src += std::string("    call(") + static_cast<char>('A' + i) + ")\n";
    src +=
      "  fun call(x: T box) => x.m(1)\n";
    TEST_COMPILE(src.c_str());
    auto callers = functions_named("Main$box_call_", "");
    ASSERT_EQ(1u, callers.size());
    size_t tests = 0;
    size_t indirect = 0;
    size_t traps = 0;
    std::set<llvm::Function*> direct;
    for(auto& inst : llvm::instructions(*callers[0]))
    {
      if(auto* compare = llvm::dyn_cast<llvm::ICmpInst>(&inst))
      {
        if(compare->getOperand(1)->getName().ends_with("$Desc"))
          tests++;
      }
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if(call == nullptr)
        continue;
      if(call->isIndirectCall())
        indirect++;
      else if(call->getIntrinsicID() == llvm::Intrinsic::trap)
        traps++;
      else if(call->getCalledFunction()->getName().contains("$box_m"))
        direct.insert(call->getCalledFunction());
    }
    EXPECT_EQ(program.tests, tests);
    EXPECT_EQ(program.direct, direct.size());
    EXPECT_EQ(program.indirect, indirect);
    EXPECT_EQ(program.traps, traps);
  }

  // A union that can hold a boxed primitive stays virtual.
  {
    const char* src =
      "class A\n"
      "  fun box add(n: U64): U64 => n\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    call(A)\n"
      "    call(U64(1))\n"
      "  fun call(x: (A box | U64)) => x.add(1)\n";
    TEST_COMPILE(src);
    auto callers = functions_named("Main$box_call_", "");
    ASSERT_EQ(1u, callers.size());
    size_t tests = 0;
    size_t direct = 0;
    size_t indirect = 0;
    size_t traps = 0;
    for(auto& inst : llvm::instructions(*callers[0]))
    {
      if(auto* compare = llvm::dyn_cast<llvm::ICmpInst>(&inst))
      {
        if(compare->getOperand(1)->getName().ends_with("$Desc"))
          tests++;
      }
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if(call == nullptr)
        continue;
      if(call->isIndirectCall())
        indirect++;
      else if(call->getIntrinsicID() == llvm::Intrinsic::trap)
        traps++;
      else if(call->getCalledFunction()->getName().contains("_add_"))
        direct++;
    }
    EXPECT_EQ(0u, tests);
    EXPECT_EQ(0u, direct);
    EXPECT_EQ(1u, indirect);
    EXPECT_EQ(0u, traps);
  }
}

// Omitted-argument direct calls keep their unguarded last branch and never
// emit a trap.
TEST_F(CodegenOptimisationTest, DirectCallWithOmittedDefaultDoesNotTrap)
{
  for(const bool two : {false, true})
  {
    SCOPED_TRACE(two);
    std::string src =
      "interface T\n"
      "  fun box m(a: U8, b: U8 = 1): (U8 | None)\n"
      "class A\n"
      "  fun box m(a: U8, b: U8 = 2): U8 => a + b\n" +
      std::string(two ?
        "class B\n"
        "  fun box m(a: U8, b: U8 = 3): U8 => a + b\n" : "") +
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    call(A)\n" +
      std::string(two ? "    call(B)\n" : "") +
      "  fun call(x: T box) => x.m(1)\n";
    TEST_COMPILE(src.c_str());
    auto callers = functions_named("Main$box_call_", "");
    ASSERT_EQ(1u, callers.size());
    size_t tests = 0;
    size_t indirect = 0;
    size_t traps = 0;
    std::set<llvm::Function*> direct;
    for(auto& inst : llvm::instructions(*callers[0]))
    {
      if(auto* compare = llvm::dyn_cast<llvm::ICmpInst>(&inst))
      {
        if(compare->getOperand(1)->getName().ends_with("$Desc"))
          tests++;
      }
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if(call == nullptr)
        continue;
      if(call->isIndirectCall())
        indirect++;
      else if(call->getIntrinsicID() == llvm::Intrinsic::trap)
        traps++;
      else if(call->getCalledFunction()->getName().contains("$box_m"))
        direct.insert(call->getCalledFunction());
    }
    EXPECT_EQ(two ? 1u : 0u, tests);
    EXPECT_EQ(two ? 2u : 1u, direct.size());
    EXPECT_EQ(0u, indirect);
    EXPECT_EQ(0u, traps);
  }
}

// A method's address comes from the vtable when the subtype needs a forwarding
// method, because nothing tests the type of the receiver.
TEST_F(CodegenOptimisationTest, AddressOfForwardingMethodUsesTheVtable)
{
  for(const bool converts : {true, false})
  {
    SCOPED_TRACE(converts);
    std::string src =
      "use @printf[I32](format: Pointer[None] tag, ...)\n"
      "interface T\n"
      "  fun box m(a: U8): (U8 | None)\n"
      "class A\n"
      "  fun box m(a: U8): " +
      std::string(converts ? "U8" : "(U8 | None)") + " => a\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    A.m(1)\n"
      "    call(A)\n"
      "  fun call(x: T box) =>\n"
      "    @printf(Pointer[None], addressof x.m)\n";
    TEST_COMPILE(src.c_str());
    auto callers = functions_named("Main$box_call_", "");
    ASSERT_EQ(1u, callers.size());
    bool found_direct = false;
    for(auto& inst : llvm::instructions(*callers[0]))
    {
      for(llvm::Value* operand : inst.operands())
      {
        auto* fn = llvm::dyn_cast<llvm::Function>(operand);
        if((fn != nullptr) && fn->getName().contains("_m_"))
          found_direct = true;
      }
    }
    if(converts)
      EXPECT_FALSE(found_direct);
    else if(!target_is_riscv(opt.triple))
      EXPECT_TRUE(found_direct);
  }
}

// Each tuple type has an LLVM struct type of its own. So a direct call can need
// another function type than the call's method has.
TEST_F(CodegenOptimisationTest, DirectCallHasTheTypeOfItsFunction)
{
  struct
  {
    const char* description;
    // The result types of T.m, U.m, A.m and B.m, and the values of A.m and B.m.
    const char* call;
    const char* other;
    const char* a;
    const char* a_value;
    const char* b;
    const char* b_value;
  } const programs[] = {
    {"own methods", "(U8, (String | None))", "(U8, (String | Bool))",
      "(U8, String)", "(a, \"\")",
      "(U8, None)", "(a, None)"},
    {"forwarding method and own method", "(String, (U8 | None))",
      "(String, (U8 | Bool))", "(String, U8)", "(\"\", a)", "(String, None)",
      "(\"\", None)"},
    {"nested tuples", "(U8, (String, (U8 | None)))",
      "(U8, (String, (U8 | Bool)))", "(U8, (String, U8))",
      "(a, (\"\", a))", "(U8, (String, None))", "(a, (\"\", None))"}};
  // If the methods of T and U can raise an error, A has one forwarding method
  // for both. Its type is the type of one of them.
  for(const auto& program : programs)
  {
    for(const bool partial : {false, true})
    {
      SCOPED_TRACE(program.description);
      SCOPED_TRACE(partial);
      const std::string raises = partial ? " ?" : "";
      std::string src =
        "trait T\n"
        "  fun box m(a: U8): " + std::string(program.call) + raises + "\n"
        "trait U\n"
        "  fun box m(a: U8): " + program.other + raises + "\n"
        "class A is (T & U)\n"
        "  fun box m(a: U8): " + program.a + " => " + program.a_value + "\n"
        "class B is T\n"
        "  fun box m(a: U8): " + program.b + " => " + program.b_value + "\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    call(A)\n"
        "    call(B)\n"
        "    other(A)\n"
        "  fun call(x: T box) => " + (partial ? "try x.m(1)? end\n" :
          "x.m(1)\n") +
        "  fun other(x: U box) => " + (partial ? "try x.m(1)? end\n" :
          "x.m(1)\n");
      TEST_COMPILE(src.c_str());
      size_t direct = 0;
      for(const char* name : {"Main$box_call_", "Main$box_other_"})
      {
        auto callers = functions_named(name, "");
        ASSERT_EQ(1u, callers.size());
        for(auto& inst : llvm::instructions(*callers[0]))
        {
          auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
          if(call == nullptr)
            continue;
          EXPECT_FALSE(call->isIndirectCall());
          auto* fn = llvm::dyn_cast<llvm::Function>(call->getCalledOperand());
          if((fn == nullptr) || !fn->getName().contains("_m_"))
            continue;
          direct++;
          EXPECT_EQ(fn->getFunctionType(), call->getFunctionType());
        }
      }
      EXPECT_EQ(3u, direct);
    }
  }
}

// Tuple parameters widened in concrete subtypes have distinct LLVM struct types
// of the same shape, so direct calls convert the argument to the callee's type.
TEST_F(CodegenOptimisationTest, DirectCallWithTupleParamHasTheTypeOfItsFunction)
{
  struct
  {
    const char* description;
    const char* call_param;
    const char* a_param;
    const char* b_param;
    const char* arg;
  } const programs[] = {
    {"flat tuple parameter", "(String, String)", "(String, (String | None))",
      "(String, (String | Bool))", "(\"a\", \"b\")"},
    {"nested tuple parameter", "(String, (String, String))",
      "(String, (String, (String | None)))",
      "(String, (String, (String | Bool)))", "(\"a\", (\"b\", \"c\"))"}};
  for(const auto& program : programs)
  {
    SCOPED_TRACE(program.description);
    std::string src =
      "trait T\n"
      "  fun box m(a: " + std::string(program.call_param) + "): U8\n"
      "trait U\n"
      "  fun box m(a: " + std::string(program.call_param) + "): U8\n"
      "class A is (T & U)\n"
      "  fun box m(a: " + std::string(program.a_param) + "): U8 => 1\n"
      "class B is T\n"
      "  fun box m(a: " + std::string(program.b_param) + "): U8 => 2\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    call(A)\n"
      "    call(B)\n"
      "    other(A)\n"
      "  fun call(x: T box) => x.m(" + std::string(program.arg) + ")\n"
      "  fun other(x: U box) => x.m(" + std::string(program.arg) + ")\n";
    TEST_COMPILE(src.c_str());
    size_t direct = 0;
    for(const char* name : {"Main$box_call_", "Main$box_other_"})
    {
      auto callers = functions_named(name, "");
      ASSERT_EQ(1u, callers.size());
      for(auto& inst : llvm::instructions(*callers[0]))
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
        if(call == nullptr)
          continue;
        EXPECT_FALSE(call->isIndirectCall());
        auto* fn = llvm::dyn_cast<llvm::Function>(call->getCalledOperand());
        if((fn == nullptr) || !fn->getName().contains("_m_"))
          continue;
        direct++;
        EXPECT_EQ(fn->getFunctionType(), call->getFunctionType());
      }
    }
    EXPECT_EQ(3u, direct);
  }
}

// With a tuple parameter, the function in the vtable is the type's own method,
// but the call still tests for each type.
TEST_F(CodegenOptimisationTest, DirectCallWithTupleArgumentTestsEachType)
{
  const char* src =
    "trait T\n"
    "  fun box m(a: (U8, U8)): U8\n"
    "class A is T\n"
    "  fun box m(a: (U8, U8)): U8 => 1\n"
    "class B is T\n"
    "  fun box m(a: (U8, U8)): U8 => 2\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    call(A)\n"
    "    call(B)\n"
    "  fun call(x: T box) => x.m((1, 2))\n";
  TEST_COMPILE(src);
  auto callers = functions_named("Main$box_call_", "");
  ASSERT_EQ(1u, callers.size());
  size_t direct = 0;
  size_t traps = 0;
  for(auto& inst : llvm::instructions(*callers[0]))
  {
    auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
    if(call == nullptr)
      continue;
    EXPECT_FALSE(call->isIndirectCall());
    if(call->getIntrinsicID() == llvm::Intrinsic::trap)
      traps++;
    else if(call->getCalledFunction()->getName().contains("_m_"))
      direct++;
  }
  EXPECT_EQ(2u, direct);
  EXPECT_EQ(1u, traps);
}

TEST_F(CodegenOptimisationTest, DispatchToForwardingMethodTraps)
{
  // Each type has its own case. The default traps only if the dispatch calls a
  // forwarding method.
  for(const bool converts : {true, false})
  {
    SCOPED_TRACE(converts);
    std::string src =
      "actor Main\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) =>\n"
      "    let s: Stepper box = if n > 1 then Looper else Plain end\n"
      "    s.step(n)\n"
      "interface Stepper\n"
      "  fun box step(n: U64): (U64 | None)\n"
      "class Plain\n"
      "  fun box step(n: U64): " + std::string(converts ? "U64" :
        "(U64 | None)") + " => n\n"
      "class Looper\n"
      "  fun box step(n: U64): (U64 | None) =>\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      Array[U64]\n"
      "      i = i + 1\n"
      "    end\n"
      "    i";
    TEST_COMPILE(src.c_str());
    auto dispatches = functions_named("_step_", ".gc.dispatch");
    ASSERT_EQ(1u, dispatches.size());
    size_t indirect = 0;
    size_t traps = 0;
    for(auto& inst : llvm::instructions(*dispatches[0]))
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if(call == nullptr)
        continue;
      if(call->isIndirectCall())
        indirect++;
      else if(call->getIntrinsicID() == llvm::Intrinsic::trap)
        traps++;
    }
    EXPECT_EQ(0u, indirect);
    EXPECT_EQ(converts ? 1u : 0u, traps);
  }

  // When a dispatch has both a forwarding subtype (needs_test) and a boxed
  // subtype (needs_vtable), the default falls back to the vtable instead of
  // trapping.
  {
    const char* src =
      "actor Main\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) =>\n"
      "    let s: Adder box =\n"
      "      if n == 1 then Looper elseif n == 2 then Plain else n end\n"
      "    s.add(n)\n"
      "interface Adder\n"
      "  fun box add(n: U64): (U64 | None)\n"
      "class Plain\n"
      "  fun box add(n: U64): U64 => n\n"
      "class Looper\n"
      "  fun box add(n: U64): (U64 | None) =>\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      Array[U64]\n"
      "      i = i + 1\n"
      "    end\n"
      "    i";
    TEST_COMPILE(src);
    auto dispatches = functions_named("_add_", ".gc.dispatch");
    ASSERT_EQ(1u, dispatches.size());
    size_t indirect = 0;
    size_t traps = 0;
    for(auto& inst : llvm::instructions(*dispatches[0]))
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if(call == nullptr)
        continue;
      if(call->isIndirectCall())
        indirect++;
      else if(call->getIntrinsicID() == llvm::Intrinsic::trap)
        traps++;
    }
    EXPECT_EQ(1u, indirect);
    EXPECT_EQ(0u, traps);
  }
}

TEST_F(CodegenOptimisationTest, DispatchCallHasTheTypeOfItsFunction)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    let s: Stepper box = if n > 1 then Looper else Plain end\n"
    "    s.step(n)\n"
    "interface Stepper\n"
    "  fun box step(n: U64): (U64, (String | None))\n"
    "class Plain\n"
    "  fun box step(n: U64): (U64, None) => (n, None)\n"
    "class Looper\n"
    "  fun box step(n: U64): (U64, (String | None)) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    (i, None)";
  TEST_COMPILE(src);
  auto dispatches = functions_named("_step_", ".gc.dispatch");
  ASSERT_EQ(1u, dispatches.size());
  size_t direct = 0;
  for(auto& inst : llvm::instructions(*dispatches[0]))
  {
    auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
    if(call == nullptr)
      continue;
    EXPECT_FALSE(call->isIndirectCall());
    auto* fn = llvm::dyn_cast<llvm::Function>(call->getCalledOperand());
    if((fn == nullptr) || !fn->getName().contains("_step_"))
      continue;
    direct++;
    EXPECT_EQ(fn->getFunctionType(), call->getFunctionType());
  }
  EXPECT_EQ(2u, direct);
}

// Non-bare forwarding methods are alwaysinline in release builds (and not in
// debug builds), including when they fill default arguments. Default-argument
// helper methods and bare forwarding methods aren't alwaysinline.
TEST_F(CodegenOptimisationTest, ForwardingMethodInlinePolicy)
{
  for(const bool release : {false, true})
  {
    for(const int mode : {0, 1, 2})
    {
      SCOPED_TRACE(release);
      SCOPED_TRACE(mode);
      const char* iface_params = (mode == 2) ? "(a: U8, b: U8 = 1)" : "(a: U8)";
      const char* class_params = (mode == 0) ? "(a: U8)" : "(a: U8, b: U8 = 2)";
      std::string src =
        "interface T\n"
        "  fun box m" + std::string(iface_params) + ": (U8 | None)\n"
        "class A\n"
        "  fun box m" + std::string(class_params) + ": U8 => a\n"
        "actor Main\n"
        "  new create(env: Env) => call(A)\n"
        "  fun call(x: T box) => x.m(1)\n";
      opt.release = release;
      TEST_COMPILE(src.c_str());
      size_t fwds = 0;
      size_t default_helpers = 0;
      for(llvm::Function* fn : functions_named("A$box_m", ""))
      {
        if(fn->getName().contains("$$d"))
        {
          default_helpers++;
          EXPECT_FALSE(fn->hasFnAttribute(llvm::Attribute::AlwaysInline));
          continue;
        }
        if(!fn->getReturnType()->isPointerTy())
          continue;
        fwds++;
        EXPECT_EQ(release,
          fn->hasFnAttribute(llvm::Attribute::AlwaysInline));
      }
      EXPECT_EQ((mode == 2) ? 2u : 1u, fwds);
      EXPECT_EQ((mode == 0) ? 0u : 1u, default_helpers);
    }
  }

  // Bare forwarding methods don't get alwaysinline, even when omitting a
  // default argument.
  {
    const char* src =
      "interface T\n"
      "  fun @m(a: U8, b: U8 = 1): (U8 | None)\n"
      "class A\n"
      "  fun @m(a: U8, b: U8 = 2): U8 => a + b\n"
      "actor Main\n"
      "  new create(env: Env) => call(A)\n"
      "  fun call(x: T box) => x.m(1)\n";
    opt.release = true;
    TEST_COMPILE(src);
    size_t fwds = 0;
    for(llvm::Function* fn : functions_named("A$m_", ""))
    {
      if(!fn->getReturnType()->isPointerTy())
        continue;
      fwds++;
      EXPECT_FALSE(fn->hasFnAttribute(llvm::Attribute::AlwaysInline));
    }
    EXPECT_EQ(1u, fwds);
  }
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
  EXPECT_TRUE(functions_named("$ref_step_", ".gc.dispatch").empty());
  EXPECT_FALSE(has_copy("$ref_step_"));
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
  EXPECT_TRUE(has_copy("Main$ref_through_"));
  EXPECT_TRUE(has_copy("Main$ref_spinner_"));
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
  EXPECT_FALSE(functions_named("$ref_visit_", "dispatch").empty());
  EXPECT_TRUE(polls_at_entry("Main$ref_walk_"));
  EXPECT_TRUE(polls_at_entry("Left$ref_visit"));
  EXPECT_TRUE(polls_at_entry("Right$ref_visit"));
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
  EXPECT_TRUE(has_copy("Main$ref_left_"));
  EXPECT_TRUE(has_copy("Main$ref_right_"));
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
  EXPECT_TRUE(has_copy("Main$ref_outer_"));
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
  EXPECT_TRUE(polls_at_entry("Main$ref_descend_"));
}

// `a` isn't live after descend consumes it, and `b` isn't during the call.
TEST_F(CodegenOptimisationTest, RecursionThatConsumesAnIsoCollects)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => descend(recover iso Array[U64] end, n)\n"
    "  fun descend(a: Array[U64] iso, n: U64) =>\n"
    "    let b: Array[U64] iso = consume a\n"
    "    Array[U64]\n"
    "    if n > 0 then descend(consume b, n - 1) end";
  TEST_COMPILE(src);
  auto copies = functions_named("Main$ref_descend_", ".gc");
  ASSERT_EQ(1u, copies.size());
  ASSERT_EQ(1u, calls_to_copies(copies[0], "Main$ref_descend_"));
  for(auto& inst : llvm::instructions(*copies[0]))
  {
    // A call that roots something passes the address of a frame record.
    auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
    if(call != nullptr && call->getCalledFunction() == copies[0])
      EXPECT_EQ(copies[0]->getArg(copies[0]->arg_size() - 1),
        call->getArgOperand(call->arg_size() - 1));
  }
}

TEST_F(CodegenOptimisationTest, EntryPollAndCallWithALivePointerAreRefused)
{
  // The collector can't trace a Pointer[None].
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => descend(Pointer[None], n)\n"
    "  fun descend(a: Pointer[None], n: U64): Bool =>\n"
    "    Array[U64]\n"
    "    if n > 0 then descend(a, n - 1) end\n"
    "    a.is_null()";
  TEST_COMPILE(src);
  auto copies = functions_named("Main$ref_descend_", ".gc");
  ASSERT_EQ(1u, copies.size());
  EXPECT_FALSE(polls_at_entry("Main$ref_descend_"));
  bool calls_ordinary = false;
  for(auto& block : *copies[0])
    for(auto& inst : block)
      if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
        if(call->getCalledFunction() != nullptr)
        {
          auto name = call->getCalledFunction()->getName();
          EXPECT_FALSE(name.ends_with(".gc"));
          if(name.starts_with("Main$ref_descend_"))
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
  EXPECT_TRUE(has_copy("Main$ref_through_"));
  EXPECT_FALSE(functions_named("$ref_step_", ".gc.dispatch").empty());
  EXPECT_TRUE(has_copy("Looper$ref_step_"));
  EXPECT_FALSE(has_copy("Plain$ref_step_"));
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
  EXPECT_TRUE(has_copy("Main$ref_through_"));
  EXPECT_TRUE(has_copy("Vec$ref_add_"));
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
  EXPECT_FALSE(has_copy("Main$ref_top_"));
  EXPECT_FALSE(has_copy("Main$ref_mid_"));
  EXPECT_FALSE(has_copy("Main$ref_leaf_"));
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
  EXPECT_TRUE(polls_at_entry("Main$ref_climb_"));
  EXPECT_TRUE(polls_before_returns("Main$ref_climb_"));
  EXPECT_EQ(3u, polls_in("Main$ref_climb_", ".gc"));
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
  EXPECT_TRUE(has_copy("Main$ref_outer_"));
  EXPECT_EQ(0u, polls_in("Main$ref_outer_", ".gc"));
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
  EXPECT_TRUE(polls_before_returns("Main$ref_even_"));
  EXPECT_TRUE(polls_before_returns("Main$ref_odd_"));
}

// On i386, all arguments are on the stack. A call to another method is only a
// jump if they're all there already.
static bool is_i386(const char* triple)
{
  return llvm::Triple(triple).getArch() == llvm::Triple::x86;
}

static const char* const NO_JUMP =
  "the arguments of the calls don't fit in this target's registers";

TEST_F(CodegenOptimisationTest, RecursionThroughInterfacePollsBeforeEachReturn)
{
  if(!llvm::Triple(opt.triple).isArch64Bit())
    GTEST_SKIP() << NO_JUMP;
  opt.release = true;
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
  EXPECT_TRUE(polls_before_returns("Main$ref_walk_"));
  // visit returns the result of its call to walk's copy directly, so it only
  // polls on entry.
  EXPECT_EQ(1u, polls_in("Left$ref_visit_", ".gc"));
  EXPECT_EQ(1u, polls_in("Right$ref_visit_", ".gc"));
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
  EXPECT_EQ(3u, polls_in("Main$ref_down_", ".gc"));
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
  EXPECT_FALSE(has_copy("Main$ref_wrap_"));
  // Entry, and the end of each branch of the returned `if`.
  EXPECT_EQ(3u, polls_in("Main$ref_down_", ".gc"));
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
  auto copies = functions_named("Main$ref_build_", ".gc");
  ASSERT_EQ(1u, copies.size());
  // One root at each of the two ends of the method.
  size_t rooted = roots_of_result_polls("Main$ref_build_");
  EXPECT_EQ(2u, rooted);
}

// Nothing collects while the ordinary call runs.
TEST_F(CodegenOptimisationTest, PollsAfterAnOrdinaryRecursiveCall)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => build(n, Array[U64])\n"
    "  fun build(n: U64, a: Array[U64]): Array[U64] =>\n"
    "    if n == 0 then return Array[U64] end\n"
    "    let below = build(n - 1, Array[U64])\n"
    "    if n == 1 then a else below end";
  TEST_COMPILE(src);
  auto copies = functions_named("Main$ref_build_", ".gc");
  ASSERT_EQ(1u, copies.size());
  size_t polls = 0;
  size_t roots = 0;
  for(auto* block : ordinary_recursion_blocks(*copies[0]))
    for(auto& inst : *block)
    {
      polls += is_poll(inst);
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if(call != nullptr && call->getCalledFunction() != nullptr &&
        call->getCalledFunction()->getName().starts_with("gc_finish_roots"))
        roots += call->arg_size() - 1;
    }
  EXPECT_EQ(1u, polls);
  // What the call returned, and `a`.
  EXPECT_EQ(2u, roots);
}

TEST_F(CodegenOptimisationTest, PollAfterAnOrdinaryCallKeepsTheResultTag)
{
  // The collector must not read the fields of an object behind a `tag`: another
  // actor can be changing them.
  for(const char* result : {"Shared tag", "(Shared tag | None)"})
  {
    SCOPED_TRACE(result);
    std::string src = std::string("class Shared\n"
      "  var items: Array[U64] = Array[U64]\n"
      "class Walker\n"
      "  var last: Array[U64] = Array[U64]\n"
      "  fun ref walk(n: U64, s: Shared tag): ") + result + " =>\n"
      "    if n == 0 then return s end\n"
      "    let below = walk(n - 1, s)\n"
      "    last = Array[U64]\n"
      "    below\n"
      "actor Main\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) => Walker.walk(n, Shared)";
    TEST_COMPILE(src.c_str());
    auto copies = functions_named("Walker$ref_walk_", ".gc");
    ASSERT_EQ(1u, copies.size());
    std::vector<uint64_t> modes;
    for(auto* block : ordinary_recursion_blocks(*copies[0]))
      DO(add_root_trace_modes(*block, modes));
    // `this` is the only root that isn't the `tag` result.
    std::sort(modes.begin(), modes.end());
    EXPECT_EQ((std::vector<uint64_t>{PONY_TRACE_MUTABLE, PONY_TRACE_OPAQUE}),
      modes);
  }
}

TEST_F(CodegenOptimisationTest, PollAfterAnOrdinaryCallKeepsAnIsoResult)
{
  // The actor owns an `iso` that a call just returned.
  for(const char* result : {"Shared iso", "Shared iso^", "(Shared iso | None)"})
  {
    SCOPED_TRACE(result);
    std::string src = std::string("class Shared\n"
      "  var items: Array[U64] = Array[U64]\n"
      "class Walker\n"
      "  fun walk(n: U64): ") + result + " =>\n"
      "    Array[U64]\n"
      "    if n == 0 then recover Shared end else walk(n - 1) end\n"
      "actor Main\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) => Walker.walk(n)";
    TEST_COMPILE(src.c_str());
    auto copies = functions_named("Walker$ref_walk_", ".gc");
    ASSERT_EQ(1u, copies.size());
    std::vector<uint64_t> modes;
    for(auto* block : ordinary_recursion_blocks(*copies[0]))
      DO(add_root_trace_modes(*block, modes));
    EXPECT_EQ((std::vector<uint64_t>{PONY_TRACE_MUTABLE}), modes);
  }
}

TEST_F(CodegenOptimisationTest, ExitPollSkipsUntraceableResult)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => raw(n)\n"
    "  fun raw(n: U64): Pointer[None] =>\n"
    "    if n == 0 then return Pointer[None] end\n"
    "    let below = raw(n - 1)\n"
    "    Array[U8]\n"
    "    below";
  TEST_COMPILE(src);
  ASSERT_TRUE(has_copy("Main$ref_raw_"));
  EXPECT_TRUE(polls_at_entry("Main$ref_raw_"));
  // The entry, and the first `return`, whose value is a constant. The poll at
  // the end can't trace `below`.
  EXPECT_EQ(2u, polls_in("Main$ref_raw_", ".gc"));
}

TEST_F(CodegenOptimisationTest, ExitPollKeepsAResultThatPointsToPlainData)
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
  ASSERT_TRUE(has_copy("Main$ref_raw_"));
  EXPECT_EQ(3u, polls_in("Main$ref_raw_", ".gc"));
  // The first `return` has a constant value, so only `below` is a root.
  EXPECT_EQ(1u, roots_of_result_polls("Main$ref_raw_"));
}

TEST_F(CodegenOptimisationTest, TailCallToOwnCopyHasNoExitPoll)
{
  opt.release = true;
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
  auto copies = functions_named("Main$ref_walk_", ".gc");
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
  EXPECT_TRUE(polls_at_entry("Main$ref_climb_"));
  EXPECT_EQ(4u, polls_in("Main$ref_climb_", ".gc"));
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
  // The entry, both error returns, and the end of the `try` body.
  EXPECT_EQ(4u, polls_in("Main$ref_climb_", ".gc"));
}

TEST_F(CodegenOptimisationTest, IfTailCallToOwnCopyHasNoPollAfterIt)
{
  opt.release = true;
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
  EXPECT_TRUE(no_poll_after_self_call("Main$ref_walk_"));
  // Entry, and the end of the branch that doesn't recurse.
  EXPECT_EQ(2u, polls_in("Main$ref_walk_", ".gc"));
}

TEST_F(CodegenOptimisationTest, MatchTailCallToOwnCopyHasNoPollAfterIt)
{
  opt.release = true;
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
  EXPECT_TRUE(no_poll_after_self_call("Main$ref_walk_"));
  EXPECT_EQ(2u, polls_in("Main$ref_walk_", ".gc"));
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
  ASSERT_TRUE(has_copy("Main$ref_filler_"));
  // Entry, `return 0`, and before returning filler's result.
  EXPECT_EQ(3u, polls_in("Main$ref_climb_", ".gc"));
}

TEST_F(CodegenOptimisationTest, ReturnedIfBeforeAThenClauseDoesNotPollBranches)
{
  // The then clause calls a method after the `if`, so the branches don't poll.
  // The `return` polls once, after the then clause.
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
  EXPECT_EQ(3u, polls_in("Main$ref_climb_", ".gc"));
  // No poll comes between the computed `if` and the then clause's call.
  auto copies = functions_named("Main$ref_climb_", ".gc");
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
  // A construct polls per branch only if nothing after it needs the method's
  // frame. Here, later statements allocate.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => walk(n)\n"
    "  fun walk(n: U64): U64 =>\n"
    "    if n == 0 then return 0 end\n"
    "    let a = if n > 2 then Array[U64] else Array[U64] end\n"
    "    let b = match n | 1 => Array[U64] else Array[U64] end\n"
    "    let below = walk(n - 1)\n"
    "    Array[U64]\n"
    "    below + 1";
  TEST_COMPILE(src);
  // Entry, `return 0`, and the end of the body.
  EXPECT_EQ(3u, polls_in("Main$ref_walk_", ".gc"));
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
  auto copies = functions_named("Main$ref_build_", ".gc");
  ASSERT_EQ(1u, copies.size());
  size_t rooted = roots_of_result_polls("Main$ref_build_");
  // One rooted poll at the end of each branch.
  EXPECT_EQ(2u, rooted);
}

TEST_F(CodegenOptimisationTest, DispatchTailCallToSomeRecursiveSkipsExitPoll)
{
  if(!llvm::Triple(opt.triple).isArch64Bit())
    GTEST_SKIP() << NO_JUMP;
  opt.release = true;
  // Plain's step loops but doesn't recurse. The same call can also run Back's
  // step, and a poll after it would stop that recursion from being a loop.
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
  // Entry and `return 0`.
  EXPECT_EQ(2u, polls_in("Main$ref_walk_", ".gc"));
}

// Walker.walk recurses with a class receiver and an object parameter. `body` is
// what follows its first allocation. WALK in it is the recursive call.
static std::string walk_program(std::string body, const char* result)
{
  const char* call = "walk(n - 1, a)";
  for(size_t at; (at = body.find("WALK")) != std::string::npos;)
    body.replace(at, 4, call);
  return std::string("use @keep[None](p: Pointer[U64])\n"
    "primitive Plain\n"
    "primitive Other\n"
    "  new create() => true\n"
    "  new other() => Array[U64]\n"
    "primitive Takes\n"
    "  new create(n: U64) => true\n"
    "primitive Allocates\n"
    "  new create() => Array[U64]\n"
    "class Holder\n"
    "  let held: Array[U64]\n"
    "  new create(a: Array[U64]) => held = a\n"
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => Walker.walk(n, Array[U64])\n"
    "class Walker\n"
    "  var f: U64 = 0\n"
    "  var g: Array[U64] = Array[U64]\n"
    "  fun ref use_it(a: Array[U64]) =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "  fun ref count_it(a: Array[U64]): U64 => 0\n"
    "  fun ref fails(n: U64): U64 ? => if n == 9 then error end; n\n"
    "  fun ref walk(n: U64, a: Array[U64]): ") + result + " =>\n"
    "    Array[U64]\n" + body;
}

// The calls that fn makes to itself.
static std::vector<llvm::CallInst*> self_calls(llvm::Function* fn)
{
  std::vector<llvm::CallInst*> calls;
  for(auto& inst : llvm::instructions(*fn))
  {
    auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
    if(call != nullptr && call->getCalledFunction() == fn)
      calls.push_back(call);
  }
  return calls;
}

// True if the call passes on the frame that its function got.
static bool passes_parent_frame(llvm::CallInst* call)
{
  llvm::Function* fn = call->getFunction();
  return call->getArgOperand(call->arg_size() - 1) ==
    fn->getArg(fn->arg_size() - 1);
}

TEST_F(CodegenOptimisationTest, CallInTailPositionPassesNoFrameAndIsATailCall)
{
  opt.release = true;
  struct
  {
    const char* body;
    const char* result;
    // One on entry, and one for each way out that isn't the recursive call.
    size_t polls;
  } const programs[] = {
    {"    if n == 0 then 7 else WALK end", "U64", 2},
    {"    if n > 0 then WALK else 7 end", "U64", 2},
    {"    if n == 0 then return 7 end\n    WALK", "U64", 2},
    {"    match n\n    | 0 => 7\n    else WALK\n    end", "U64", 2},
    {"    match n\n    | 5 => WALK\n    | 0 => 7\n    else 8\n    end", "U64",
      3},
    {"    match n\n    | 0 => f = 1\n    else WALK\n    end", "None", 2},
    {"    if n == 0 then return end\n    WALK", "None", 2},
    {"    if n > 0 then WALK end", "None", 2},
    {"    if n == 0 then return end\n    WALK\n    None", "None", 2},
    {"    if n > 0 then\n      WALK\n      return\n    end\n    f = 1", "None",
      2},
    {"    if n > 0 then\n      let r = WALK\n      return r\n    end\n    7",
      "U64", 2},
    {"    if n == 0 then return 7 end\n    WALK\n    7", "U64", 2},
    {"    if n == 0 then return 7 end\n    WALK\n    n", "U64", 2},
    {"    if n == 0 then return Plain end\n    WALK\n    Plain", "Plain", 2},
    {"    if n == 0 then return 7 end\n    let r = WALK\n    r", "U64", 2},
    {"    if n == 0 then return 7 end\n    var r = WALK\n    r", "U64", 2},
    {"    if n == 0 then return 7 end\n    let r = WALK\n    let s = r\n    s",
      "U64", 2},
    {"    if n == 0 then return 7 end\n    let r = WALK\n    r + n", "U64", 2},
    {"    if n == 0 then return a end\n    let r = WALK\n    consume r",
      "Array[U64]", 2},
    {"    let r = if n == 0 then 7 else WALK end\n    r", "U64", 2},
    {"    var r = n\n    if n > 0 then r = WALK end\n    r", "U64", 2},
    {"    if n == 0 then return 7 end\n"
      "    recover walk(n - 1, recover Array[U64] end) end", "U64", 2},
    {"    try\n      if n == 9 then error end\n"
      "      if n == 0 then 7 else WALK end\n    else 0 end", "U64", 3},
    {"    try\n      if n > 0 then error end\n      7\n"
      "    else WALK end", "U64", 2},
    // The argument can raise an error, but not the call.
    {"    try walk(fails(n)?, a) else 0 end", "U64", 2},
    // An earlier collecting call that passes a frame doesn't matter.
    {"    use_it(a)\n    if n == 0 then 7 else WALK end", "U64", 2},
    // The address isn't in the stack frame.
    {"    @keep(addressof f)\n    if n == 0 then 7 else WALK end", "U64", 2},
    // The called copy keeps `this` alive, because it returns `this` too.
    {"    if n == 0 then return this end\n    WALK\n    this", "Walker", 2},
    {"    if n > 0 then WALK end\n    this", "Walker", 2},
    {"    if n > 0 then\n      WALK\n    else\n      use_it(a)\n    end\n"
      "    this", "Walker", 2},
    {"    match n\n    | 0 => f = 1\n    | 1 => use_it(a)\n    else WALK\n"
      "    end\n    this", "Walker", 3},
    {"    if n > 0 then\n      WALK\n      return this\n    end\n"
      "    use_it(a)\n    this", "Walker", 2},
    {"    if n > 0 then\n      WALK\n      this\n    else\n      this\n"
      "    end", "Walker", 2},
    // The same for a parameter.
    {"    if n == 0 then return a end\n    WALK\n    a", "Array[U64]", 2},
    {"    match n\n    | 0 => a\n    | 1 => use_it(a); a\n    else\n"
      "      WALK\n      a\n    end", "Array[U64]", 3},
    {"    if n == 0 then\n      a\n    else\n      WALK\n    end",
      "Array[U64]", 2},
    // The ways out that don't go through the `return` still poll.
    {"    if n > 0 then return WALK end\n    7", "U64", 2},
    {"    if n > 0 then return WALK end\n    this", "Walker", 2},
    {"    if n > 0 then return WALK end\n    use_it(a)\n    a", "Array[U64]",
      2},
    {"    if n > 0 then return if n == 9 then 8 else WALK end end\n    7",
      "U64", 3},
    {"    if n > 0 then\n      return match n\n      | 9 => 8\n"
      "      else WALK\n      end\n    end\n    7", "U64", 3},
    // A `then` clause that needs no frame can run after the call.
    {"    try\n      if n == 0 then error end\n      return WALK\n    end\n"
      "    7", "U64", 2},
    {"    try\n      if n == 0 then error end\n      return WALK\n"
      "    then\n      None\n    end\n    7", "U64", 2},
    {"    try\n      if n > 0 then error end\n    else\n      return WALK\n"
      "    then\n      None\n    end\n    7", "U64", 2},
    {"    try\n      if n == 0 then error end\n      let r = WALK\n"
      "      return r\n    end\n    7", "U64", 2},
  };
  for(auto& program : programs)
  {
    SCOPED_TRACE(program.body);
    std::string src = walk_program(program.body, program.result);
    TEST_COMPILE(src.c_str());
    auto copies = functions_named("Walker$ref_walk_", ".gc");
    ASSERT_EQ(1u, copies.size());
    auto calls = self_calls(copies[0]);
    ASSERT_EQ(1u, calls.size());
    EXPECT_TRUE(calls[0]->isTailCall());
    EXPECT_TRUE(passes_parent_frame(calls[0]));
    EXPECT_TRUE(no_poll_after_self_call("Walker$ref_walk_"));
    EXPECT_EQ(program.polls, polls_in("Walker$ref_walk_", ".gc"));
  }
}

// The number of calls to `callee` in fn that come after a call to a function
// whose name starts with `prefix`, in the same block.
static size_t calls_after(llvm::Function* fn, const char* prefix,
  const char* callee)
{
  size_t count = 0;
  for(auto& block : *fn)
  {
    bool after = false;
    for(auto& inst : block)
    {
      auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
      if(call == nullptr || call->getCalledFunction() == nullptr)
        continue;
      llvm::StringRef name = call->getCalledFunction()->getName();
      count += after && (name == callee);
      after |= name.starts_with(prefix);
    }
  }
  return count;
}

// A call that returns a Pointer[None] or a NullablePointer tells the runtime
// that the actor has one. After a tail call, the caller does that.
TEST_F(CodegenOptimisationTest, OnlyTheCallerMarksAPointerFromATailCall)
{
  opt.release = true;
  struct
  {
    std::string type;
    std::string value;
  } const pointers[] = {
    {"Pointer[None]", "Pointer[None]"},
    {"NullablePointer[S]", "NullablePointer[S].none()"}};
  for(auto& [type, value] : pointers)
  {
    SCOPED_TRACE(type);
    std::string src = std::string("struct S\n"
      "actor Main\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) =>\n"
      "    let p = Walker(") + value + ").walk(n)\n"
      "    Walker(p)\n"
      "class Walker\n"
      "  let _p: " + type + "\n"
      "  new create(p: " + type + ") => _p = p\n"
      "  fun ref walk(n: U64): " + type + " =>\n"
      "    Array[U64]\n"
      "    if n == 0 then _p else walk(n - 1) end";
    TEST_COMPILE(src.c_str());

    auto copies = functions_named("Walker$ref_walk_", ".gc");
    ASSERT_EQ(1u, copies.size());
    ASSERT_EQ(1u, self_calls(copies[0]).size());
    EXPECT_TRUE(self_calls(copies[0])[0]->isTailCall());
    EXPECT_EQ(0u, calls_after(copies[0], "Walker$ref_walk_",
      "ponyint_gc_native_alias"));

    size_t marks = 0;
    for(auto* behavior : functions_named("Main$tag_run_", ""))
      marks += calls_after(behavior, "Walker$ref_walk_",
        "ponyint_gc_native_alias");
    EXPECT_GT(marks, 0u);
  }
}

// Only the result of the tail call goes to the caller without a mark.
TEST_F(CodegenOptimisationTest, APointerFromAnotherCallIsMarked)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => Walker.walk(n)\n"
    "class Walker\n"
    "  var _p: Pointer[None] = Pointer[None]\n"
    "  fun ref walk(n: U64): Pointer[None] =>\n"
    "    Array[U64]\n"
    "    if n > 2 then\n"
    "      walk(n - 1)\n"
    "    else\n"
    "      let q = other()\n"
    "      _p = q\n"
    "      q\n"
    "    end\n"
    "  fun ref other(): Pointer[None] => _p";
  opt.release = true;
  TEST_COMPILE(src);
  auto copies = functions_named("Walker$ref_walk_", ".gc");
  ASSERT_EQ(1u, copies.size());
  EXPECT_EQ(0u, calls_after(copies[0], "Walker$ref_walk_",
    "ponyint_gc_native_alias"));
  EXPECT_EQ(1u, calls_after(copies[0], "Walker$ref_other_",
    "ponyint_gc_native_alias"));
}

TEST_F(CodegenOptimisationTest, BranchPollsRootThisIfTheMethodReturnsIt)
{
  opt.release = true;
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => Walker.walk(n)\n"
    "class Walker\n"
    "  fun ref walk(n: U64): Walker =>\n"
    "    if n > 0 then walk(n - 1) else Array[U64] end\n"
    "    this";
  TEST_COMPILE(src);
  EXPECT_EQ(1u, roots_of_result_polls("Walker$ref_walk_", "this"));
}

TEST_F(CodegenOptimisationTest, BranchPollsRootAParameterThatIsReturned)
{
  opt.release = true;
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => Walker.walk(n, 1, Array[U64])\n"
    "class Walker\n"
    "  fun ref walk(n: U64, m: U64, a: Array[U64]): Array[U64] =>\n"
    "    if n > 0 then walk(n - 1, m, a) else Array[U64] end\n"
    "    a";
  TEST_COMPILE(src);
  EXPECT_EQ(1u, roots_of_result_polls("Walker$ref_walk_", "a"));
}

TEST_F(CodegenOptimisationTest, BranchPollsRootThisAndAValueThatIsAssigned)
{
  // The assignment can still read the value of the branch after its poll.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => Walker.walk(n)\n"
    "class Walker\n"
    "  fun ref walk(n: U64): Walker =>\n"
    "    if n > 0 then walk(n - 1) end\n"
    "    let r = if n > 1 then Array[U64] else Array[U64] end\n"
    "    this";
  TEST_COMPILE(src);
  // Both in each branch of the second `if`.
  EXPECT_EQ(4u, roots_of_result_polls("Walker$ref_walk_"));
}

TEST_F(CodegenOptimisationTest, BranchWithAnUntraceableValueLeavesTheLastPoll)
{
  for(const char* result : {"Walker", "None"})
  {
    SCOPED_TRACE(result);
    std::string src = std::string("struct Cell\n"
      "actor Main\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) => Walker.walk(n)\n"
      "class Walker\n"
      "  fun ref walk(n: U64): ") + result + " =>\n"
      "    if n > 0 then walk(n - 1) end\n"
      "    Array[U64]\n"
      "    recover if n == 3 then Cell else Cell end end\n"
      "    " + (std::string(result) == "None" ? "None" : "this");
    TEST_COMPILE(src.c_str());
    // The entry and the end.
    EXPECT_EQ(2u, polls_in("Walker$ref_walk_", ".gc"));
  }
}

// A `then` clause that only reads `this` can run after the call. A partial call
// can't be a tail call.
TEST_F(CodegenOptimisationTest, TryAroundACallThatKeepsThis)
{
  opt.release = true;
  struct
  {
    const char* body;
    bool tail;
  } const programs[] = {
    {"  fun ref walk(n: U64): Walker =>\n"
      "    Array[U64]\n"
      "    try\n"
      "      if n == 9 then error end\n"
      "      if n > 0 then walk(n - 1) end\n"
      "    then\n"
      "      this\n"
      "    end\n"
      "    this", true},
    {"  fun ref walk(n: U64): Walker ? =>\n"
      "    Array[U64]\n"
      "    if n == 9 then error end\n"
      "    if n > 0 then walk(n - 1)? end\n"
      "    this", false}};
  for(auto& program : programs)
  {
    SCOPED_TRACE(program.body);
    std::string src = std::string("actor Main\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) => ") + (program.tail ? "Walker.walk(n)\n" :
        "try Walker.walk(n)? end\n") + "class Walker\n" + program.body;
    TEST_COMPILE(src.c_str());
    auto copies = functions_named("Walker$ref_walk_", ".gc");
    ASSERT_EQ(1u, copies.size());
    auto calls = self_calls(copies[0]);
    ASSERT_EQ(1u, calls.size());
    EXPECT_EQ(program.tail, calls[0]->isTailCall());
    EXPECT_EQ(program.tail, passes_parent_frame(calls[0]));
  }
}

// With --mutate, a method can return `None` in place of `this`.
TEST_F(CodegenOptimisationTest, ReturningThisInAMutatedMethodPassesTheFrame)
{
  opt.mutate = true;
  std::string src = walk_program(
    "    if n == 0 then return this end\n    WALK\n    this", "Walker");
  TEST_COMPILE(src.c_str());
  auto copies = functions_named("Walker$ref_walk_", ".gc");
  ASSERT_EQ(1u, copies.size());
  auto calls = self_calls(copies[0]);
  ASSERT_EQ(1u, calls.size());
  EXPECT_FALSE(passes_parent_frame(calls[0]));
}

TEST_F(CodegenOptimisationTest, ActorThatReturnsThisAfterItselfIsATailCall)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => walk(n)\n"
    "  fun ref walk(n: U64): Main =>\n"
    "    Array[U64]\n"
    "    if n > 0 then walk(n - 1) end\n"
    "    this";
  opt.release = true;
  TEST_COMPILE(src);
  auto copies = functions_named("Main$ref_walk_", ".gc");
  ASSERT_EQ(1u, copies.size());
  auto calls = self_calls(copies[0]);
  ASSERT_EQ(1u, calls.size());
  EXPECT_TRUE(calls[0]->isTailCall());
  EXPECT_TRUE(passes_parent_frame(calls[0]));
  EXPECT_EQ(2u, polls_in("Main$ref_walk_", ".gc"));
}

TEST_F(CodegenOptimisationTest, CallNotInTailPositionPassesItsFrame)
{
  opt.release = true;
  // An object is live after each of these calls, so the call gets a frame
  // record.
  struct
  {
    const char* body;
    const char* result;
  } const programs[] = {
    {"    if n == 0 then return end\n    WALK\n    use_it(a)", "None"},
    {"    if n == 0 then return end\n    WALK\n    a.push(n)", "None"},
    {"    if n == 0 then return end\n    WALK\n    ignores(a)\n"
      "  fun ignores(a: Array[U64]) => None", "None"},
    {"    if n > 0 then twice(WALK) else 0 end\n"
      "  fun twice(x: U64): U64 => x + x", "U64"},
    {"    if n > 0 then twice_plus(WALK) else 0 end\n"
      "  fun twice_plus(x: U64): U64 => (x * 2) + 1", "U64"},
    {"    if n > 0 then plus_two(WALK) else 0 end\n"
      "  fun \\noinline\\ plus_two(x: U64): U64 => x + 2", "U64"},
    {"    if n > 0 then plus_two(WALK) else 0 end\n"
      "  fun plus_two(x: F64): F64 => x + 2", "F64"},
    {"    if n > 0 then larger(WALK, n) else 0 end\n"
      "  fun larger(x: U64, y: U64): U64 => if x > y then x else y end",
      "U64"},
    {"    if n > 0 then sum(WALK, count_it(a)) else 0 end\n"
      "  fun sum(x: U64, y: U64): U64 => x + y", "U64"},
    {"    match WALK\n    | let x: Array[U64] => x\n    | None => a\n    end",
      "(Array[U64] | None)"},
    {"    if n > 0 then allocates(WALK) else 0 end\n"
      "  fun ref allocates(x: U64): U64 => Array[U64]; x + x", "U64"},
    {"    if n == 0 then return end\n    let r = WALK\n    use_it(a)", "None"},
    {"    if n == 0 then return Holder(a) end\n    WALK\n    Holder(a)",
      "Holder"},
    {"    if n == 0 then return end\n    WALK\n    f = f + 1", "None"},
    {"    if n == 0 then return Plain end\n    WALK\n"
      "    (use_it(a); Plain).create()", "Plain"},
    {"    if n == 0 then return Takes(0) end\n    WALK\n"
      "    Takes(count_it(a))", "Takes"},
    {"    if n == 0 then return a end\n    g = WALK", "Array[U64]"},
    {"    if n > 0 then WALK end\n    use_it(a)", "None"},
    {"    try\n      if n == 9 then error end\n      if n > 0 then WALK end\n"
      "    then\n      use_it(a)\n    end", "None"},
    {"    try\n      if n == 9 then error end\n      if n > 0 then WALK end\n"
      "    then\n      use_it(a)\n      None\n    end", "None"},
    {"    try\n      if n == 9 then error end\n"
      "      if n > 0 then\n        WALK\n        return\n      end\n"
      "    then\n      use_it(a)\n    end", "None"},
    {"    try\n      if n == 0 then error end\n      return WALK\n"
      "    then\n      use_it(a)\n    end\n    7", "U64"},
    // Only the outer clause reads `a`.
    {"    try\n      try\n        if n == 0 then error end\n"
      "        return WALK\n      then\n        None\n      end\n"
      "    then\n      use_it(a)\n    end\n    7", "U64"},
  };
  for(auto& program : programs)
  {
    SCOPED_TRACE(program.body);
    std::string src = walk_program(program.body, program.result);
    TEST_COMPILE(src.c_str());
    auto copies = functions_named("Walker$ref_walk_", ".gc");
    ASSERT_EQ(1u, copies.size());
    auto calls = self_calls(copies[0]);
    ASSERT_EQ(1u, calls.size());
    EXPECT_FALSE(calls[0]->isTailCall());
    EXPECT_FALSE(passes_parent_frame(calls[0]));
  }
}

// A collection can only trace an `iso` that this actor still owns. In each
// method whose call collects, the actor still owns the object while `churn`
// runs, or has only a `tag` left. The types or a later read of `x` show that.
// In `alias_kept`, nothing shows it: the alias could be that of a variable that
// was consumed. In the others, another actor can own the object by then.
TEST_F(CodegenOptimisationTest, CallWithAnIsoThatMayBeSentIsOrdinary)
{
  const char* src =
    "class C\n"
    "  var x: U64 = 0\n"
    "  fun iso gift(o: Other): None => o.take(consume this)\n"
    "  fun size(): U64 => x\n"
    "actor Other\n"
    "  be take(c: C iso) => None\n"
    "  be take_with(c: C iso, n: U64) => None\n"
    "class Holder\n"
    "  var kept: C tag = C\n"
    "  var last: Array[U64] = Array[U64]\n"
    "  fun ref churn(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      last = Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n"
    "  fun keep(x: C tag, n: U64) => None\n"
    "  fun size_of(x: C iso, n: U64): U64 => x.size()\n"
    "  fun ref owned(o: Other, x: C iso): U64 =>\n"
    "    size_of(consume x, churn())\n"
    "  fun ref sent_later(o: Other, x: C iso) =>\n"
    "    o.take_with(consume x, churn())\n"
    "  fun ref alias_kept(o: Other, x: C iso) =>\n"
    "    keep(x, churn())\n"
    "  fun ref alias_read(o: Other, x: C iso) =>\n"
    "    keep(x, churn())\n"
    "    o.take(consume x)\n"
    "  fun ref alias_replaced(o: Other, x: C iso) =>\n"
    "    var y: C iso = consume x\n"
    "    keep(y, (o.take(consume y); y = recover C end; churn()))\n"
    "    o.take(consume y)\n"
    "  fun ref alias_typed(o: Other, x: C iso!) =>\n"
    "    keep(x, churn())\n"
    "  fun ref chain_kept(o: Other, x: C iso) =>\n"
    "    o.take_with((consume x).>size().>size(), churn())\n"
    "  fun ref made(o: Other, x: C iso) =>\n"
    "    o.take_with(recover C.>size() end, churn())\n"
    "  fun ref union_sent(o: Other, x: (C iso | None)) =>\n"
    "    match consume x\n"
    "    | let y: C iso if (o.take(consume y); churn() == 3) => None\n"
    "    | let z: Any tag => None\n"
    "    end\n"
    "  fun ref tuple_sent(o: Other, x: C iso) =>\n"
    "    (_, (let a: C iso, (o.take(consume a); churn(); this).last)) =\n"
    "      (U64(0), (consume x, Array[U64]))\n"
    "  fun ref alias_sent(o: Other, x: C iso) =>\n"
    "    keep(x, (o.take(consume x); churn()))\n"
    "  fun ref chain_sent(o: Other, x: C iso) =>\n"
    "    keep((consume x).>gift(o), churn())\n"
    "  fun ref capture_sent(o: Other, x: C iso) =>\n"
    "    match consume x\n"
    "    | let y: C iso if (o.take(consume y); churn() == 3) => None\n"
    "    | let z: C tag => kept = z\n"
    "    end\n"
    "  fun ref recover_sent(o: Other) =>\n"
    "    match recover C end\n"
    "    | let y: C iso if (o.take(consume y); churn() == 3) => None\n"
    "    | let z: C tag => kept = z\n"
    "    end\n"
    "  fun ref recover_tag(o: Other) =>\n"
    "    keep(recover tag C end, churn())\n"
    "actor Main\n"
    "  let h: Holder = Holder\n"
    "  let o: Other = Other\n"
    "  new create(env: Env) =>\n"
    "    run()\n"
    "    argument_sent(recover C end, o)\n"
    "    Fieldless(recover C end, o)\n"
    "    no_site(o)\n"
    "  be no_site(o': Other) => o'.take(recover C end)\n"
    "  be run() =>\n"
    "    h.owned(o, recover C end)\n"
    "    h.alias_sent(o, recover C end)\n"
    "    h.chain_sent(o, recover C end)\n"
    "    h.capture_sent(o, recover C end)\n"
    "    h.sent_later(o, recover C end)\n"
    "    h.alias_kept(o, recover C end)\n"
    "    h.union_sent(o, recover C end)\n"
    "    h.tuple_sent(o, recover C end)\n"
    "    h.alias_read(o, recover C end)\n"
    "    h.alias_replaced(o, recover C end)\n"
    "    let c: C iso = recover C end\n"
    "    h.alias_typed(o, c)\n"
    "    h.chain_kept(o, recover C end)\n"
    "    h.made(o, recover C end)\n"
    "    h.recover_sent(o)\n"
    "    h.recover_tag(o)\n"
    "  be argument_sent(x: C iso, o': Other) =>\n"
    "    (x, (o'.take(consume x); h.churn()))\n"
    "actor Fieldless\n"
    "  new create(x: C iso, o: Other) =>\n"
    "    let h = Holder\n"
    "    (x, (o.take(consume x); h.churn()))\n";
  TEST_COMPILE(src);
  auto copy_calls = [&](const char* method, const char* suffix)
  {
    auto found = functions_named(method, suffix);
    EXPECT_FALSE(found.empty()) << method;
    size_t count = 0;
    for(auto* fn : found)
      count += calls_to_copies(fn, "Holder$ref_churn_");
    return count;
  };
  EXPECT_EQ(1u, copy_calls("Holder$ref_owned_", ".gc"));
  EXPECT_EQ(1u, copy_calls("Holder$ref_alias_read_", ".gc"));
  EXPECT_EQ(0u, copy_calls("Holder$ref_alias_replaced_", ".gc"));
  EXPECT_EQ(1u, copy_calls("Holder$ref_alias_typed_", ".gc"));
  EXPECT_EQ(1u, copy_calls("Holder$ref_chain_kept_", ".gc"));
  EXPECT_EQ(1u, copy_calls("Holder$ref_made_", ".gc"));
  EXPECT_EQ(0u, copy_calls("Holder$ref_alias_sent_", ".gc"));
  // The result of the chain is a `tag`, so the collector doesn't read it.
  EXPECT_EQ(1u, copy_calls("Holder$ref_chain_sent_", ".gc"));
  EXPECT_EQ(0u, copy_calls("Holder$ref_capture_sent_", ".gc"));
  // The call that sends the object comes after the collecting one.
  EXPECT_EQ(1u, copy_calls("Holder$ref_sent_later_", ".gc"));
  EXPECT_EQ(0u, copy_calls("Holder$ref_alias_kept_", ".gc"));
  EXPECT_EQ(0u, copy_calls("Holder$ref_union_sent_", ".gc"));
  EXPECT_EQ(0u, copy_calls("Holder$ref_tuple_sent_", ".gc"));
  // Inside the `recover`, the same object is a `ref`.
  EXPECT_EQ(0u, copy_calls("Holder$ref_recover_sent_", ".gc"));
  EXPECT_EQ(1u, copy_calls("Holder$ref_recover_tag_", ".gc"));
  EXPECT_EQ(0u, copy_calls("Main$tag_argument_sent_", ""));
  EXPECT_EQ(0u, copy_calls("Fieldless$tag_create_", ""));
  // The collector doesn't read an object behind a `tag`.
  for(const char* method :
    {"Holder$ref_chain_sent_", "Holder$ref_alias_typed_",
      "Holder$ref_recover_tag_"})
  {
    SCOPED_TRACE(method);
    std::vector<uint64_t> modes;
    for(auto* fn : functions_named(method, ".gc"))
    {
      for(auto& inst : llvm::instructions(*fn))
      {
        auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst);
        auto* trace = (store == nullptr) ? nullptr :
          llvm::dyn_cast<llvm::Function>(store->getValueOperand());
        if(trace != nullptr && trace->getName().starts_with("gc_trace_frame"))
          DO(add_trace_modes(*trace, modes));
      }
    }
    EXPECT_EQ(1, std::count(modes.begin(), modes.end(),
      static_cast<uint64_t>(PONY_TRACE_OPAQUE)));
  }
  EXPECT_TRUE(names_are_dropped());
}

// A method that only computes with numbers has nothing to collect.
TEST_F(CodegenOptimisationTest, LoopThatOnlyComputesHasNoCollectingCopy)
{
  const char* src =
    "use @pony_exitcode[None](code: I32)\n"
    "actor Main\n"
    "  var total: U64 = 0\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    let w = Walker\n"
    "    total = w.computes(n) + w.generic[U64](n, n)\n"
    "    w.generic[(U64 | None)](n, n)\n"
    "    w.boxes(n)\n"
    "    w.result_box(n)\n"
    "    w.calls_c(n)\n"
    "    w.stores(n)\n"
    "class Walker\n"
    "  var count: U64 = 0\n"
    "  var last: (U64 | None) = None\n"
    "  fun ref computes(n: U64): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      count = count + if (i and 1) == 0 then i else 2 end\n"
    "      i = i + 1\n"
    "    end\n"
    "    count\n"
    "  fun generic[A: Any val](n: U64, a: A): U64 =>\n"
    "    var i: U64 = 0\n"
    "    repeat\n"
    "      let b: A = a\n"
    "      i = i + 1\n"
    "    until i >= n end\n"
    "    i\n"
    "  fun boxes(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      let box': (U64 | None) = i\n"
    "      i = i + 1\n"
    "    end\n"
    "  fun result_box(n: U64): (U64 | None) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do i = i + 1 end\n"
    "    i\n"
    "  fun calls_c(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      @pony_exitcode(0)\n"
    "      i = i + 1\n"
    "    end\n"
    "  fun ref stores(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      last = i\n"
    "      i = i + 1\n"
    "    end";
  TEST_COMPILE(src);
  EXPECT_FALSE(has_copy("Walker$ref_computes_"));
  // Only the one for (U64 | None).
  EXPECT_EQ(1u, functions_named("Walker$ref_generic_", ".gc").size());
  EXPECT_TRUE(has_copy("Walker$ref_boxes_"));
  EXPECT_TRUE(has_copy("Walker$ref_result_box_"));
  EXPECT_TRUE(has_copy("Walker$ref_calls_c_"));
  EXPECT_TRUE(has_copy("Walker$ref_stores_"));
}

// The collector can't trace the Pointer[None] that is live during the calls in
// the first two statements of `run`. One of those calls is an argument of
// another, and one has no result.
TEST_F(CodegenOptimisationTest, CallsThatCannotTraceARootAreOrdinary)
{
  const char* src =
    "use @make_pointer[Pointer[None]]()\n"
    "actor Main\n"
    "  var last: Array[U64] = Array[U64]\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    use_it(@make_pointer(), churn(churn(n)))\n"
    "    use_it(@make_pointer(), (nothing(n); n))\n"
    "    churn(n)\n"
    "  fun use_it(p: Pointer[None], n: U64) => None\n"
    "  fun ref churn(n: U64): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      last = Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n"
    "  fun ref nothing(n: U64) => churn(n)";
  TEST_COMPILE(src);
  auto behaviors = functions_named("Main$tag_run_", "");
  size_t copies = 0;
  for(auto* fn : behaviors)
    copies += calls_to_copies(fn, "Main$ref_");
  // The last statement's call.
  EXPECT_EQ(1u, copies);
}

// make() is an ordinary call, because its caller holds a Pointer[None] then.
// What it returns is a root during churn().
TEST_F(CodegenOptimisationTest, ResultOfAnOrdinaryCallIsARoot)
{
  const char* src =
    "use @make_pointer[Pointer[None]]()\n"
    "class Box\n"
    "  fun take(p: Pointer[None]) => None\n"
    "actor Main\n"
    "  var last: Array[U64] = Array[U64]\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    keep(make(n).>take(@make_pointer()), churn(n))\n"
    "  fun keep(a: Box, n: U64) => None\n"
    "  fun ref make(n: U64): Box => churn(n); Box\n"
    "  fun ref churn(n: U64): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      last = Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i";
  TEST_COMPILE(src);
  auto behaviors = functions_named("Main$tag_run_", "");
  size_t made = 0;
  for(auto* fn : behaviors)
    made += calls_to_copies(fn, "Main$ref_make_");
  EXPECT_EQ(0u, made);
  EXPECT_EQ((std::vector<size_t>{1}), roots_of_calls("Main$tag_run_"));
}

// Both branches assign `a`, but code generation skips one of them.
TEST_F(CodegenOptimisationTest, LocalAssignedInAConstantIfIsARoot)
{
  for(const char* condition : {"if true", "if false", "ifdef windows",
    "ifdef not windows"})
  {
    SCOPED_TRACE(condition);
    std::string src = std::string(
      "actor Main\n"
      "  var last: Array[U64] = Array[U64]\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) =>\n"
      "    var a: Array[U64]\n"
      "    let b: U64 = ") + condition + " then a = Array[U64]; 1\n"
      "      else a = Array[U64]; 2 end\n"
      "    churn(n + b)\n"
      "    last = a\n"
      "  fun ref churn(n: U64) =>\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      last = Array[U64]\n"
      "      i = i + 1\n"
      "    end";
    TEST_COMPILE(src.c_str());
    EXPECT_EQ((std::vector<size_t>{1}), roots_of_calls("Main$tag_run_"));
  }
}

// The operand's type is a union of tuples, which C.pair returns unboxed.
TEST_F(CodegenOptimisationTest, GuardRootsAnUnboxedOperandOfAUnionType)
{
  const char* src =
    "class Name\n"
    "  var n: U64 = 0\n"
    "  fun size(): U64 => n\n"
    "trait T\n"
    "  fun pair(): ((Name ref, U64) | (Name val, U64) | None)\n"
    "  fun walk(n: U64): U64 =>\n"
    "    match pair()\n"
    "    | (let s: Name box, let b: U64) if churn(n) => 1\n"
    "    | (let s: Name box, let b: U64) => s.size()\n"
    "    else 0 end\n"
    "  fun churn(n: U64): Bool =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i == 7\n"
    "class C is T\n"
    "  fun pair(): ((Name ref, U64) | (Name val, U64)) => (Name, 1)\n"
    "actor Main\n"
    "  new create(env: Env) => run()\n"
    "  be run() => C.walk(1000)\n";
  TEST_COMPILE(src);
  EXPECT_EQ((std::vector<size_t>{1}), roots_of_calls("C$ref_walk_"));
  // The collector's trace function gets the tuple, and not a pointer.
  EXPECT_FALSE(llvm::verifyModule(*llvm::unwrap(compile->module)));
}

// Each value gets more than one static type, or holds its object in a tuple.
TEST_F(CodegenOptimisationTest, CallRootsAValueOnce)
{
  struct
  {
    const char* description;
    const char* body;
    std::vector<size_t> roots;
  } const programs[] = {
    {"recover to val", "keep(recover val Array[U64] end, churn(n))", {1}},
    {"recover to tag", "know(recover tag Array[U64] end, churn(n))", {1}},
    {"tuple with a Bool", "pair((n > 1, Array[U64]), churn(n))", {1}},
    {"rest of a tuple assignment",
      "(_, (let a: Array[U64], box_of(churn(n)).held)) =\n"
      "      (n, (Array[U64], Array[U64]))\n"
      "    last = a", {2}}};
  for(const auto& program : programs)
  {
    SCOPED_TRACE(program.description);
    std::string src = std::string(
      "class Box\n"
      "  var held: Array[U64] = Array[U64]\n"
      "actor Main\n"
      "  var last: Array[U64] = Array[U64]\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) =>\n"
      "    ") + program.body + "\n"
      "  fun keep(a: Array[U64] box, n: U64) => None\n"
      "  fun know(a: Array[U64] tag, n: U64) => None\n"
      "  fun pair(a: (Bool, Array[U64]), n: U64) => None\n"
      "  fun box_of(n: U64): Box => Box\n"
      "  fun ref churn(n: U64): U64 =>\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      last = Array[U64]\n"
      "      i = i + 1\n"
      "    end\n"
      "    i";
    TEST_COMPILE(src.c_str());
    EXPECT_EQ(program.roots, roots_of_calls("Main$tag_run_"));
  }
}

// In the module of the trait's package, @take has an integer where the
// default method gives it a pointer. The pointer is live during the call of
// size(), and the collector can't trace it, so that call can't collect.
TEST_F(CodegenOptimisationTest, PointerArgumentConvertedToAnIntegerIsNotLost)
{
  const char* package =
    "use @take[None](p: Pointer[None], n: U64)\n"
    "use @make_pointer[Pointer[None]]()\n"
    "trait Filler\n"
    "  fun ref size(): U64\n"
    "  fun ref fill() => @take(@make_pointer(), size())\n";
  const char* src =
    "use \"filler\"\n"
    "use @take[None](p: USize, n: U64)\n"
    "class C is Filler\n"
    "  var last: Array[U64] = Array[U64]\n"
    "  fun raw(p: USize) => @take(p, 1)\n"
    "  fun ref size(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      last = Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n"
    "actor Main\n"
    "  new create(env: Env) => run()\n"
    "  be run() =>\n"
    "    let c = C\n"
    "    c.raw(1)\n"
    "    c.fill()";
  add_module("filler", package);
  TEST_COMPILE(src);
  auto converts = [](llvm::Function* fn)
  {
    for(auto& inst : llvm::instructions(*fn))
      if(llvm::isa<llvm::PtrToIntInst>(&inst))
        return true;
    return false;
  };
  // The ordinary function and the collecting copy.
  auto functions = functions_named("C$ref_fill_", "");
  ASSERT_EQ(2u, functions.size());
  for(auto* fn : functions)
  {
    EXPECT_TRUE(converts(fn));
    EXPECT_EQ(0u, calls_to_copies(fn, "C$ref_size_"));
  }
}

// The stack check has to go when the collecting call does.
TEST_F(CodegenOptimisationTest, RecursiveCallThatCannotTraceARootIsOrdinary)
{
  const char* src =
    "use @make_pointer[Pointer[None]]()\n"
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => walk(n)\n"
    "  fun walk(n: U64): U64 =>\n"
    "    Array[U64]\n"
    "    if n == 0 then 0 else use_it(@make_pointer(), walk(n - 1)) end\n"
    "  fun use_it(p: Pointer[None], n: U64): U64 => n";
  TEST_COMPILE(src);
  auto copies = functions_named("Main$ref_walk_", ".gc");
  ASSERT_EQ(1u, copies.size());
  EXPECT_EQ(0u, calls_to_copies(copies[0], "Main$ref_walk_"));
  size_t ordinary = 0;
  for(auto& inst : llvm::instructions(*copies[0]))
  {
    auto* branch = llvm::dyn_cast<llvm::CondBrInst>(&inst);
    if(branch != nullptr && llvm::isa<llvm::Constant>(branch->getCondition()))
      EXPECT_TRUE(
        llvm::cast<llvm::Constant>(branch->getCondition())->isNullValue());
    auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
    if(call != nullptr && call->getCalledFunction() != nullptr)
    {
      auto name = call->getCalledFunction()->getName();
      EXPECT_NE("ponyint_gc_has_stack", name);
      ordinary += name.starts_with("Main$ref_walk_");
    }
  }
  EXPECT_EQ(1u, ordinary);
}

// `filler` doesn't read its receiver after the loop, so only the caller's root
// keeps the object alive until `keep` gets it.
TEST_F(CodegenOptimisationTest, ChainedCallRootsItsReceiver)
{
  const char* src =
    "class Filler\n"
    "  fun filler(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => keep(Filler.>filler(n).>filler(n))\n"
    "  fun keep(f: Filler) => None";
  TEST_COMPILE(src);
  EXPECT_EQ((std::vector<size_t>{1, 1}), roots_of_calls("Main$tag_run_"));
}

// During each call, its own receiver is still an object that the actor owns.
TEST_F(CodegenOptimisationTest, ChainedCallOnAnIsoRootsIt)
{
  const char* src =
    "class Filler\n"
    "  fun ref filler(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => run(3, recover Filler end)\n"
    "  be run(n: U64, f: Filler iso) =>\n"
    "    keep((consume f).>filler(n).>filler(n))\n"
    "  fun keep(f: Filler iso) => None";
  TEST_COMPILE(src);
  EXPECT_EQ((std::vector<size_t>{1, 1}), roots_of_calls("Main$tag_run_"));
}

// `f` is read after both calls, so the actor still owns the object. The second
// call's receiver is the first one's under another name.
TEST_F(CodegenOptimisationTest, ChainedCallOnAnIsoThatIsReadLaterRootsIt)
{
  const char* src =
    "class Filler\n"
    "  fun ref filler(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => run(3, recover Filler end)\n"
    "  be run(n: U64, f: Filler iso) =>\n"
    "    f.>filler(n).>filler(n)\n"
    "    keep(consume f)\n"
    "  fun keep(f: Filler iso) => None";
  TEST_COMPILE(src);
  EXPECT_EQ((std::vector<size_t>{1, 1}), roots_of_calls("Main$tag_run_"));
}

// What nothing reads later is no root, also if the collector couldn't trace it.
TEST_F(CodegenOptimisationTest, CallRootsOnlyWhatIsLive)
{
  struct
  {
    const char* description;
    const char* body;
  } const programs[] = {
    {"consumed local that gets a new value",
      "var a: Array[U64] iso = recover Array[U64] end\n"
      "    give(consume a)\n"
      "    churn(n)\n"
      "    a = recover Array[U64] end\n"
      "    give(consume a)"},
    {"consumed local that gets a new value in a loop",
      "var a: Array[U64] iso = recover Array[U64] end\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      give(consume a)\n"
      "      churn(n)\n"
      "      a = recover Array[U64] end\n"
      "      i = i + 1\n"
      "    end"},
    {"local that a case consumes before it returns, and the other path reads",
      "var a: Array[U64] iso = recover Array[U64] end\n"
      "    match n\n"
      "    | 5 =>\n"
      "      give(consume a)\n"
      "      churn(n)\n"
      "      return\n"
      "    end\n"
      "    give(consume a)"},
    {"pointer", "let p = @make_pointer()\n"
      "    @take(p)\n"
      "    churn(n)"},
    {"local whose address a branch takes", "if n > 5 then\n"
      "      var p = @make_pointer()\n"
      "      @fill(addressof p)\n"
      "    end\n"
      "    churn(n)"},
    {"local whose address is taken later", "churn(n)\n"
      "    var p = @make_pointer()\n"
      "    @fill(addressof p)"},
    {"local whose address a later branch takes", "churn(n)\n"
      "    if n > 5 then\n"
      "      var p = @make_pointer()\n"
      "      @fill(addressof p)\n"
      "    end"},
    {"local whose address the other branch takes", "if n > 5 then\n"
      "      var p = @make_pointer()\n"
      "      @fill(addressof p)\n"
      "    else\n"
      "      churn(n)\n"
      "    end"},
    {"local whose address each iteration takes", "var i: U64 = 0\n"
      "    while i < n do\n"
      "      churn(n)\n"
      "      var p = @make_pointer()\n"
      "      @fill(addressof p)\n"
      "      i = i + 1\n"
      "    end"}};
  for(const auto& program : programs)
  {
    SCOPED_TRACE(program.description);
    std::string src = std::string(
      "use @make_pointer[Pointer[U8]]()\n"
      "use @take[None](p: Pointer[U8])\n"
      "use @fill[None](p: Pointer[Pointer[U8]])\n"
      "actor Main\n"
      "  var last: Array[U64] = Array[U64]\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) =>\n"
      "    ") + program.body + "\n"
      "  fun give(a: Array[U64] iso) => None\n"
      "  fun ref churn(n: U64): U64 =>\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      last = Array[U64]\n"
      "      i = i + 1\n"
      "    end\n"
      "    i";
    TEST_COMPILE(src.c_str());
    EXPECT_EQ((std::vector<size_t>{0}), roots_of_calls("Main$tag_run_"));
  }
}

// Code generation must box a number for the union only after `churn`, because
// the box has no static type. In the last program, the value has two union
// types: one with a `ref` from the `if`, and one with an `iso` from the
// `recover`.
TEST_F(CodegenOptimisationTest, CallDuringAnExpressionOfAUnionType)
{
  struct
  {
    const char* body;
    std::vector<size_t> roots;
  } const programs[] = {
    // The clause runs after the body and after the `else` clause.
    {"last = try number(n)? else None then churn(n) end", {0, 0}},
    {"last = try if n > 3 then error end else n then churn(n) end", {0, 0}},
    // The condition runs before the first iteration and after each one.
    {"last = while churn(n) < 3 do U64(1) else None end", {0, 0}},
    {"last = repeat\n        if n == 3 then continue end\n        n\n"
      "      until churn(n) > 3 else None end", {0, 0}},
    {"last = while n > 3 do try break n then churn(n) end else None end", {0}},
    {"let t: ((U64 | None), U64) = (n, churn(n))\n    last = t._1", {0}},
    {"pair(recover if n > 3 then Array[U64] else Fixed end end, churn(n))",
      {1}}};
  for(const auto& program : programs)
  {
    SCOPED_TRACE(program.body);
    std::string src = std::string(
      "class val Fixed\n"
      "  new val create() => None\n"
      "actor Main\n"
      "  var last: Any val = None\n"
      "  var kept: Array[U64] = Array[U64]\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) =>\n"
      "    ") + program.body + "\n"
      "  fun pair(a: (Array[U64] val | Fixed), n: U64) => None\n"
      "  fun number(n: U64): U64 ? => if n == 9 then error end; n\n"
      "  fun ref churn(n: U64): U64 =>\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      kept = Array[U64]\n"
      "      i = i + 1\n"
      "    end\n"
      "    i";
    TEST_COMPILE(src.c_str());
    auto roots = roots_of_calls("Main$tag_run_");
    std::sort(roots.begin(), roots.end());
    EXPECT_EQ(program.roots, roots);
  }
}

// The send copies the tuple to the stack to trace it.
TEST_F(CodegenOptimisationTest, LoopThatSendsAUnionOfTuplesCollects)
{
  const char* src =
    "class val A\n"
    "  new val create() => None\n"
    "class val B\n"
    "  new val create() => None\n"
    "actor Other\n"
    "  be take(p: ((A, U8) | (B, U8))) => None\n"
    "actor Main\n"
    "  let other: Other = Other\n"
    "  var last: Array[U64] = Array[U64]\n"
    "  new create(env: Env) => run(3, (A, 1))\n"
    "  be run(n: U64, p: ((A, U8) | (B, U8))) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      churn(n)\n"
    "      other.take(p)\n"
    "      i = i + 1\n"
    "    end\n"
    "  fun ref churn(n: U64): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      last = Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i";
  TEST_COMPILE(src);
  EXPECT_EQ(1u, roots_of_calls("Main$tag_run_").size());
  EXPECT_EQ(1u, polls_in("Main$tag_run_", ""));
}

TEST_F(CodegenOptimisationTest, LocalWhoseAddressIsTakenIsARoot)
{
  for(const char* body : {
    "var a = Array[U64]\n"
      "    churn(n)\n"
      "    @fill(addressof a, 1)",
    "var a = Array[U64]\n"
      "    if n > 5 then churn(n) end\n"
      "    @fill(addressof a, 1)",
    "var a = Array[U64]\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      churn(n)\n"
      "      i = i + 1\n"
      "    end\n"
      "    @fill(addressof a, 1)",
    "if var a = Array[U64]; n > 5 then\n"
      "      if n > 6 then churn(n) end\n"
      "      @fill(addressof a, 1)\n"
      "    end",
    // The actor still collects if it didn't take the address.
    "var a = Array[U64]\n"
      "    if n > 5 then @fill(addressof a, 1) end\n"
      "    churn(n)\n"
      "    last = a",
    // The local is consumed and assigned again between its `addressof` and the
    // call.
    "var a = Array[U64]\n"
      "    churn(n)\n"
      "    @fill(addressof a,\n"
      "      (let r = take(consume a); a = Array[U64]; r))",
    "var a = Array[U64]\n"
      "    churn(n)\n"
      "    @fill(addressof a,\n"
      "      if n > 5 then\n"
      "        let r = take(consume a)\n"
      "        a = Array[U64]\n"
      "        r\n"
      "      else\n"
      "        1\n"
      "      end)"})
  {
    SCOPED_TRACE(body);
    std::string src = std::string(
      "use @fill[None](p: Pointer[Array[U64]], n: U64)\n"
      "actor Main\n"
      "  var last: Array[U64] = Array[U64]\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) =>\n"
      "    ") + body + "\n"
      "  fun take(a: Array[U64]): U64 => 1\n"
      "  fun ref churn(n: U64): U64 =>\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      last = Array[U64]\n"
      "      i = i + 1\n"
      "    end\n"
      "    i";
    TEST_COMPILE(src.c_str());
    EXPECT_EQ((std::vector<size_t>{1}), roots_of_calls("Main$tag_run_"));
  }
}

// A C function can get the addresses of several locals in one call.
TEST_F(CodegenOptimisationTest, EveryLocalWhoseAddressIsTakenIsARoot)
{
  struct { const char* args; std::vector<size_t> roots; } cases[] = {
    {"addressof a, addressof b", {2}},
    {"addressof b, addressof a", {2}},
    {"addressof a, addressof a", {1}},
    {"addressof a, addressof p", {2}},
    {"addressof p, addressof a", {2}},
    // The collector can't trace `q`, so the call doesn't collect.
    {"addressof a, addressof q", {}},
    {"addressof q, addressof a", {}}};

  for(auto& test : cases)
  {
    SCOPED_TRACE(test.args);
    std::string src = std::string(
      "use @fill[None](p: Pointer[None] tag, q: Pointer[None] tag)\n"
      "use @make_pointer[Pointer[U8]]()\n"
      "actor Main\n"
      "  var last: Array[U64] = Array[U64]\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) =>\n"
      "    var a = Array[U64]\n"
      "    var b = Array[U64]\n"
      "    var p = @make_pointer()\n"
      "    var q = Pointer[None]\n"
      "    churn(n)\n"
      "    @fill(") + test.args + ")\n"
      "  fun ref churn(n: U64): U64 =>\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      last = Array[U64]\n"
      "      i = i + 1\n"
      "    end\n"
      "    i";
    TEST_COMPILE(src.c_str());
    EXPECT_EQ(test.roots, roots_of_calls("Main$tag_run_"));
    EXPECT_TRUE(names_are_dropped());
  }
}

// The object is garbage except for the address of its field, which C gets only
// after the call that collects.
TEST_F(CodegenOptimisationTest, AddressOfAFieldIsARoot)
{
  const char* src =
    "use @pony_os_lseek[I64](p: Pointer[U64], n: U64)\n"
    "class Counter\n"
    "  var count: U64 = 0\n"
    "actor Main\n"
    "  var last: Array[U64] = Array[U64]\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    @pony_os_lseek(addressof make(n).count, churn(n))\n"
    "  fun make(n: U64): Counter => Counter\n"
    "  fun ref churn(n: U64): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      last = Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i";
  TEST_COMPILE(src);
  EXPECT_EQ((std::vector<size_t>{1}), roots_of_calls("Main$tag_run_"));
  for(auto* fn : functions_named("Main$tag_run_", ""))
    for(auto& inst : llvm::instructions(*fn))
      if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
        if(call->getCalledFunction() != nullptr)
          EXPECT_NE(call->getCalledFunction()->getName(),
            "ponyint_gc_native_alias");
}

// C code that keeps the address of `a` can read or write `a` at any later time.
// The roots don't account for those accesses. So the actor has to stop
// collecting before anything gets the address.
TEST_F(CodegenOptimisationTest, ActorStopsCollectingBeforeAnAddressOfALocal)
{
  const char* src =
    "use @fill[None](p: Pointer[Array[U64]], n: U64)\n"
    "actor Main\n"
    "  var last: Array[U64] = Array[U64]\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    var a = Array[U64]\n"
    "    churn(n)\n"
    "    @fill(addressof a, churn(n))\n"
    "  fun ref churn(n: U64): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      last = Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i";
  TEST_COMPILE(src);
  std::vector<std::string> calls;
  for(auto* fn : functions_named("Main$tag_run_", ""))
    for(auto& inst : llvm::instructions(*fn))
      if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
        if(call->getCalledFunction() != nullptr)
        {
          auto name = call->getCalledFunction()->getName();
          if(name == "ponyint_gc_native_alias")
            calls.push_back("stops");
          else if(name.starts_with("Main$ref_churn_"))
            calls.push_back("churn");
        }
  ASSERT_LE(3u, calls.size());
  calls.resize(3);
  EXPECT_EQ((std::vector<std::string>{"churn", "stops", "churn"}), calls);
}

// Each iteration makes a new object, and sends it only after the collecting
// call.
TEST_F(CodegenOptimisationTest, CallInALoopRootsAnIsoThatIsSentLater)
{
  const char* src =
    "actor Other\n"
    "  be take(a: Array[U64] iso, n: U64) => None\n"
    "actor Main\n"
    "  var last: Array[U64] = Array[U64]\n"
    "  let other: Other = Other\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      other.take(recover Array[U64] end, churn(n))\n"
    "      i = i + 1\n"
    "    end\n"
    "  fun ref churn(n: U64): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      last = Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i";
  TEST_COMPILE(src);
  EXPECT_EQ((std::vector<size_t>{1}), roots_of_calls("Main$tag_run_"));
}

// The method boxes its number for the union and then polls, so the box is a
// root of that poll.
TEST_F(CodegenOptimisationTest, ExitPollRootsABoxedResult)
{
  for(const char* body : {
    "(n: U64): (U64 | None) =>\n"
      "    if n == 0 then None else walk(n - 1); Array[U64]; n end",
    "(n: U64): (U64 | None) =>\n"
      "    if n > 0 then walk(n - 1); Array[U64]; n else None end",
    "(n: U64): (U64 | None) =>\n"
      "    match n\n"
      "    | 0 => None\n"
      "    else walk(n - 1); Array[U64]; n end",
    "(n: U64): (U64 | None) =>\n"
      "    try\n"
      "      if n == 0 then error end\n"
      "      walk(n - 1)\n"
      "      Array[U64]\n"
      "      n\n"
      "    else None end",
    "(n: U64): (U64 | None) =>\n"
      "    try\n"
      "      if n > 0 then error end\n"
      "      None\n"
      "    else walk(n - 1); Array[U64]; n end",
    "(n: U64): (U64 | None) =>\n"
      "    if n > 0 then walk(n - 1); Array[U64]; return n end\n"
      "    None",
    "(n: U64): (U64 | None) =>\n"
      "    if n == 0 then return None end\n"
      "    walk(n - 1)\n"
      "    Array[U64]\n"
      "    n",
    "(n: U64): (U64 | None) ? =>\n"
      "    if n > 9 then error end\n"
      "    if n > 0 then walk(n - 1)?; Array[U64]; return n end\n"
      "    None",
    "(n: U64): (U64 | None) ? =>\n"
      "    if n == 0 then error end\n"
      "    walk(n - 1)?\n"
      "    Array[U64]\n"
      "    n"})
  {
    SCOPED_TRACE(body);
    std::string src = std::string(
      "actor Main\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) => ") +
      ((strstr(body, " ? =>") != nullptr) ? "try walk(n)? end" : "walk(n)") +
      "\n  fun walk" + body;
    TEST_COMPILE(src.c_str());
    EXPECT_EQ(1u, roots_of_result_polls("Main$ref_walk_"));
  }
}

// A partial method returns its result together with an error flag.
TEST_F(CodegenOptimisationTest, PollAfterAnOrdinaryPartialCallNeedsNoObject)
{
  struct
  {
    const char* type;
    const char* value;
    size_t polls;
  } const programs[] = {{"U64", "n", 1}, {"Array[U64]", "Array[U64]", 0}};
  for(const auto& program : programs)
  {
    SCOPED_TRACE(program.type);
    std::string src = std::string(
      "actor Main\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) => try walk(n)? end\n"
      "  fun walk(n: U64): ") + program.type + " ? =>\n"
      "    Array[U64]\n"
      "    if n == 9 then error end\n"
      "    if n == 0 then " + program.value + " else walk(n - 1)? end";
    TEST_COMPILE(src.c_str());
    auto copies = functions_named("Main$ref_walk_", ".gc");
    ASSERT_EQ(1u, copies.size());
    size_t polls = 0;
    for(auto* block : ordinary_recursion_blocks(*copies[0]))
      for(auto& inst : *block)
        polls += is_poll(inst);
    EXPECT_EQ(program.polls, polls);
  }
}

// The branch that code generation skips has no value.
TEST_F(CodegenOptimisationTest, ConstantIfWhoseBranchJumpsAwayCompiles)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => f(3); try g(3)? end; h(3)\n"
    "  fun f(n: U64): U64 =>\n"
    "    let x: U64 = if true then return 7 else n end\n"
    "    x + 1\n"
    "  fun g(n: U64): U64 ? =>\n"
    "    (let a: U64, let b: U64) = ifdef windows then error else (n, 1) end\n"
    "    a + b\n"
    "  fun h(n: U64): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do i = i + (if false then 1 else break 3 end) end\n"
    "    i";
  TEST_COMPILE(src);
}

// The collector can trace everything that is live during both calls. In the
// second program, a Pointer[None] is live at the top of the loop, so the loop
// can't poll. The path with the call doesn't need that pointer.
TEST_F(CodegenOptimisationTest, CallInALoopThatCannotPollCollects)
{
  struct
  {
    const char* held;
    const char* type;
    size_t polls;
  } const programs[] = {
    {"n", "U64", 1}, {"@make_pointer()", "Pointer[None]", 0}};
  for(const auto& program : programs)
  {
    SCOPED_TRACE(program.held);
    std::string src = std::string(
      "use @make_pointer[Pointer[None]]()\n"
      "actor Main\n"
      "  var last: Array[U64] = Array[U64]\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) =>\n"
      "    var i: U64 = 0\n"
      "    use_it(") + program.held + ",\n"
      "      while i < n do\n"
      "        i = i + 1\n"
      "        if i < 3 then continue end\n"
      "        churn(i)\n"
      "        return\n"
      "      else\n"
      "        i\n"
      "      end)\n"
      "  fun use_it(p: " + program.type + ", n: U64) => None\n"
      "  fun ref churn(n: U64) =>\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      last = Array[U64]\n"
      "      i = i + 1\n"
      "    end";
    TEST_COMPILE(src.c_str());
    size_t copies = 0;
    for(auto* fn : functions_named("Main$tag_run_", ""))
      copies += calls_to_copies(fn, "Main$ref_churn_");
    EXPECT_EQ(1u, copies);
    EXPECT_EQ(program.polls, polls_in("Main$tag_run_", ""));
  }
}

// A `while` generates its condition before the poll at the top of the body, and
// again after the body. A `repeat` generates it only after the body.
TEST_F(CodegenOptimisationTest, CallInALoopConditionCollects)
{
  for(const char* loop : {"while churn(i) < n do i = i + 1 end",
    "repeat i = i + 1 until churn(i) >= n end"})
  {
    SCOPED_TRACE(loop);
    std::string src = std::string(
      "actor Main\n"
      "  var last: Array[U64] = Array[U64]\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) =>\n"
      "    var i: U64 = 0\n"
      "    ") + loop + "\n"
      "  fun ref churn(n: U64): U64 =>\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      last = Array[U64]\n"
      "      i = i + 1\n"
      "    end\n"
      "    i";
    TEST_COMPILE(src.c_str());
    size_t copies = 0;
    size_t calls = 0;
    for(auto* fn : functions_named("Main$tag_run_", ""))
    {
      copies += calls_to_copies(fn, "Main$ref_churn_");
      for(auto& inst : llvm::instructions(*fn))
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
        calls += call != nullptr && call->getCalledFunction() != nullptr &&
          call->getCalledFunction()->getName().starts_with("Main$ref_churn_");
      }
    }
    EXPECT_EQ(*loop == 'w' ? 2u : 1u, calls);
    EXPECT_EQ(calls, copies);
  }
}

// These calls aren't in tail position, but no object is live after them.
TEST_F(CodegenOptimisationTest, CallWithNothingLiveAfterItPassesTheParentFrame)
{
  opt.release = true;
  struct
  {
    const char* body;
    const char* result;
  } const programs[] = {
    {"    if n == 0 then return Other end\n    WALK\n    Other.other()",
      "Other"},
    {"    if n == 0 then return Allocates end\n    WALK\n    Allocates",
      "Allocates"},
  };
  for(auto& program : programs)
  {
    SCOPED_TRACE(program.body);
    std::string src = walk_program(program.body, program.result);
    TEST_COMPILE(src.c_str());
    auto copies = functions_named("Walker$ref_walk_", ".gc");
    ASSERT_EQ(1u, copies.size());
    auto calls = self_calls(copies[0]);
    ASSERT_EQ(1u, calls.size());
    EXPECT_FALSE(calls[0]->isTailCall());
    EXPECT_TRUE(passes_parent_frame(calls[0]));
  }
}

static bool is_collecting(llvm::CallInst* call)
{
  return call->getCalledFunction()->getName().contains(".gc");
}

// How many recursive calls in fn only collect while enough of the stack is
// left.
static size_t stack_checks_in(llvm::Function* fn)
{
  size_t count = 0;
  for(auto& inst : llvm::instructions(*fn))
    if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
      if(call->getCalledFunction() != nullptr &&
        call->getCalledFunction()->getName() == "ponyint_gc_has_stack")
        count++;
  return count;
}

TEST_F(CodegenOptimisationTest, PartialCallInATryPassesItsFrame)
{
  opt.release = true;
  // If the call raises an error, an `else` clause reads `b`.
  for(const char* body : {
    "    try step(n - 1, a)? else b end",
    "    try\n"
    "      if n == 9 then error end\n"
    "      b\n"
    "    else\n"
    "      try step(n - 1, a)? else b end\n"
    "    end",
    "    try\n"
    "      if n > 1 then\n"
    "        let r = step(n - 1, a)?\n"
    "        return r\n"
    "      end\n"
    "      a\n"
    "    else\n"
    "      b\n"
    "    end"})
  {
    SCOPED_TRACE(body);
    std::string src = std::string("actor Main\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) => Walker.walk(n, Array[U64])\n"
      "class Walker\n"
      "  fun ref step(n: U64, a: Array[U64]): Array[U64] ? =>\n"
      "    if n == 9 then error end\n"
      "    walk(n, a)\n"
      "  fun ref walk(n: U64, a: Array[U64]): Array[U64] =>\n"
      "    let b = Array[U64]\n") + body;
    TEST_COMPILE(src.c_str());
    auto copies = functions_named("Walker$ref_walk_", ".gc");
    ASSERT_EQ(1u, copies.size());
    size_t calls = 0;
    for(auto& inst : llvm::instructions(*copies[0]))
    {
      auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
      if(call == nullptr || call->getCalledFunction() == nullptr ||
        !call->getCalledFunction()->getName().contains("step"))
        continue;
      // The other call runs when not enough of the stack is left.
      if(!is_collecting(call))
        continue;
      calls++;
      EXPECT_FALSE(call->isTailCall());
      EXPECT_FALSE(passes_parent_frame(call));
    }
    EXPECT_EQ(1u, calls);
    EXPECT_EQ(1u, stack_checks_in(copies[0]));
  }
}

// The calls that fn makes to walk and other.
static std::vector<llvm::CallInst*> walker_calls(llvm::Function* fn)
{
  std::vector<llvm::CallInst*> calls;
  for(auto& inst : llvm::instructions(*fn))
  {
    auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
    if(call == nullptr || call->getCalledFunction() == nullptr)
      continue;
    llvm::StringRef name = call->getCalledFunction()->getName();
    if(name.starts_with("Walker$ref_walk_") ||
      name.starts_with("Walker$ref_other_"))
      calls.push_back(call);
  }
  return calls;
}

// If fn has one recursive call that checks the stack, returns the collecting
// one of the two calls that it has there. Otherwise returns nullptr.
static llvm::CallInst* checked_collecting_call(llvm::Function* fn)
{
  auto calls = walker_calls(fn);
  if(stack_checks_in(fn) != 1 || calls.size() != 2 ||
    is_collecting(calls[0]) == is_collecting(calls[1]))
    return nullptr;
  return is_collecting(calls[0]) ? calls[0] : calls[1];
}

// deep can't call walk. Only the `then` clause reads `a` after the call.
TEST_F(CodegenOptimisationTest, ReturnedCallRootsWhatAThenClauseReads)
{
  opt.release = true;
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => Walker.walk(n, Array[U64])\n"
    "class Walker\n"
    "  fun ref walk(n: U64, a: Array[U64]): U64 =>\n"
    "    try\n"
    "      if n == 10 then error end\n"
    "      return deep(n)\n"
    "    then\n"
    "      use_it(a)\n"
    "    end\n"
    "    7\n"
    "  fun ref deep(n: U64): U64 =>\n"
    "    Array[U64]\n"
    "    if n > 0 then return deep(n - 1) end\n"
    "    7\n"
    "  fun ref use_it(a: Array[U64]) => None";
  TEST_COMPILE(src);
  auto copies = functions_named("Walker$ref_walk_", ".gc");
  ASSERT_EQ(1u, copies.size());
  size_t calls = 0;
  for(auto& inst : llvm::instructions(*copies[0]))
  {
    auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
    if(call == nullptr || call->getCalledFunction() == nullptr ||
      !call->getCalledFunction()->getName().starts_with("Walker$ref_deep_"))
      continue;
    calls++;
    EXPECT_TRUE(is_collecting(call));
    EXPECT_FALSE(passes_parent_frame(call));
  }
  EXPECT_EQ(1u, calls);
  // The frame record holds `this` and `a`.
  size_t in_frame = 0;
  for(auto& inst : llvm::instructions(*copies[0]))
    if(auto* frame = llvm::dyn_cast<llvm::AllocaInst>(&inst))
      if(frame->getName().starts_with("gc_frame"))
        if(auto* type = llvm::dyn_cast<llvm::StructType>(
          frame->getAllocatedType()))
          in_frame = type->getNumElements() - 2;
  EXPECT_EQ(2u, in_frame);
}

// The dispose runs after the call.
TEST_F(CodegenOptimisationTest, ReturnedCallInAWithBlockChecksTheStack)
{
  opt.release = true;
  std::string src = walk_program(
    "    with d = Disposes do\n"
    "      if n > 0 then return WALK end\n"
    "    end\n"
    "    7", "U64") + "\nclass Disposes\n"
    "  new ref create() => None\n"
    "  fun ref dispose() => None";
  TEST_COMPILE(src.c_str());
  auto copies = functions_named("Walker$ref_walk_", ".gc");
  ASSERT_EQ(1u, copies.size());
  EXPECT_NE(nullptr, checked_collecting_call(copies[0]));
}

// The dispose of `d` runs after the inner `if`, so its branches don't poll.
TEST_F(CodegenOptimisationTest, ReturnedIfInAWithBlockDoesNotPollBranches)
{
  opt.release = true;
  std::string src = walk_program(
    "    with d = Disposes do\n"
    "      if n > 0 then return if n == 9 then 8 else 6 end end\n"
    "    end\n"
    "    if n > 5 then WALK else 7 end", "U64") + "\nclass Disposes\n"
    "  new ref create() => None\n"
    "  fun ref dispose() => None";
  TEST_COMPILE(src.c_str());
  // The entry, the `return`, and the last branch. The recursive call goes to a
  // copy that polls.
  EXPECT_EQ(3u, polls_in("Walker$ref_walk_", ".gc"));
}

TEST_F(CodegenOptimisationTest, LoopInAReturnPolls)
{
  std::string src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => Walker.count(n)\n"
    "class Walker\n"
    "  fun ref count(n: U64): U64 =>\n"
    "    var i: U64 = 0\n"
    "    if n > 1 then\n"
    "      return while i < n do Array[U64]; i = i + 1 else 0 end\n"
    "    end\n"
    "    7";
  TEST_COMPILE(src.c_str());
  EXPECT_EQ(1u, polls_in("Walker$ref_count_", ".gc"));
}

// Something runs after each of these recursive calls, so a collecting call
// keeps a stack frame.
TEST_F(CodegenOptimisationTest, RecursiveCallBeforeAReadChecksTheStack)
{
  struct
  {
    const char* body;
    const char* result;
    // After the call, no object is live except the call's own result.
    bool nothing_live = false;
  } const programs[] = {
    // It's the called copy's `a` that stays alive, not this one.
    {"    if n == 0 then return a end\n    walk(n - 1, Array[U64])\n    a",
      "Array[U64]"},
    // The called copy can return another object, and not keep `a` or `this`
    // alive.
    {"    if n == 0 then return Array[U64] end\n    WALK\n    a",
      "Array[U64]"},
    {"    if n == 0 then\n      Array[U64]\n    else\n      WALK\n      a\n"
      "    end", "Array[U64]"},
    {"    if n > 0 then\n      WALK\n      a\n    else\n      Array[U64]\n"
      "    end", "Array[U64]"},
    {"    match n\n    | 0 => Array[U64]\n    else\n      WALK\n      a\n"
      "    end", "Array[U64]"},
    {"    if n == 0 then return Walker end\n    WALK\n    this", "Walker"},
    {"    if n > 0 then\n      WALK\n      return this\n    end\n    Walker",
      "Walker"},
    // It's the called copy's `this` that stays alive, not this one.
    {"    if n == 0 then return this end\n    Walker.WALK\n    this", "Walker"},
    {"    let b = Array[U64]\n    if n == 0 then return b end\n"
      "    let r = WALK\n    b", "Array[U64]"},
    // If the call doesn't run, `r` is still `a` when the branch polls.
    {"    var r = a\n    if n > 0 then r = WALK end\n    r", "Array[U64]",
      true},
    // The inner `return` returns another object, and doesn't keep `this` alive.
    {"    if n == 0 then\n"
      "      return if f == 1 then return Array[U64] else this end\n"
      "    end\n    WALK\n    this", "(Walker | Array[U64])"},
    {"    if n > 0 then plus_two(WALK) else 0 end\n"
      "  fun plus_two(x: U64): U64 => x + 2", "U64"},
    {"    if n > 0 then both(WALK, n) else 0 end\n"
      "  fun both(x: U64, y: U64): U64 => x xor y", "U64"},
    {"    if n > 0 then WALK end\n    nothing()\n  fun nothing() => None",
      "None"},
    {"    if n > 0 then return plus_two(WALK) end\n    0\n"
      "  fun plus_two(x: U64): U64 => x + 2", "U64"},
    {"    try\n      if n == 0 then error end\n      return WALK\n"
      "    then\n      nothing()\n    end\n    7\n  fun nothing() => None",
      "U64"},
    {"    match WALK\n    | let x: Array[U64] => x\n"
      "    | let x: None => x\n    end", "(Array[U64] | None)", true},
    {"    if n > 0 then first(WALK, 1) else 0 end\n"
      "  fun first(x: U64, y: U64): U64 => x", "U64"},
    {"    if n > 0 then WALK / 3 else 1 end", "U64", true},
    {"    if n > 0 then WALK << 1 else 1 end", "U64", true},
    {"    if n > 0 then WALK * 2 else 1 end", "F64", true},
    {"    if n > 0 then (WALK; 2.0) + 1 else 1 end", "F64", true},
    {"    if n > 0 then not WALK else true end", "Bool", true},
    {"    if n > 0 then if WALK then true else false end else true end",
      "Bool", true},
    {"    if n > 0 then match \\exhaustive\\ WALK | true => true\n"
      "    | false => false end else true end", "Bool", true},
    {"    match n | let x: U64 if (n > 0) and WALK => true else false end",
      "Bool", true},
    // other could keep `this` or `a` alive, but that isn't checked.
    {"    if n > 0 then other(n - 1, a) end\n    this\n"
      "  fun ref other(n: U64, a: Array[U64]): Walker =>\n"
      "    Array[U64]\n    if n > 0 then walk(n - 1, a) end\n    this",
      "Walker"},
    {"    if n > 0 then other(n - 1, a) end\n    a\n"
      "  fun ref other(n: U64, a: Array[U64]): Array[U64] =>\n"
      "    Array[U64]\n    if n > 0 then walk(n - 1, a) end\n    a",
      "Array[U64]"},
  };
  for(auto& program : programs)
  {
    SCOPED_TRACE(program.body);
    std::string src = walk_program(program.body, program.result);
    for(bool release : {true, false})
    {
      SCOPED_TRACE(release);
      opt.release = release;
      TEST_COMPILE(src.c_str());
      auto copies = functions_named("Walker$ref_walk_", ".gc");
      ASSERT_EQ(1u, copies.size());
      llvm::CallInst* call = checked_collecting_call(copies[0]);
      ASSERT_NE(nullptr, call);
      EXPECT_FALSE(call->isTailCall());
      EXPECT_EQ(program.nothing_live, passes_parent_frame(call));
    }
  }
}

TEST_F(CodegenOptimisationTest, CallInAnIftypeIsAJump)
{
  opt.release = true;
  for(const char* body : {
    "    iftype A <: U64 then\n"
    "      if n == 0 then 7 else walk[A](n - 1) end\n"
    "    else 8 end",
    "    iftype A <: U8 then 8 else\n"
    "      if n == 0 then 7 else walk[A](n - 1) end\n"
    "    end"})
  {
    SCOPED_TRACE(body);
    std::string src = std::string(
      "actor Main\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) => walk[U64](n)\n"
      "  fun walk[A: Any val](n: U64): U64 =>\n"
      "    Array[U64]\n") + body;
    TEST_COMPILE(src.c_str());
    auto copies = functions_named("Main$ref_walk_", ".gc");
    ASSERT_EQ(1u, copies.size());
    auto calls = self_calls(copies[0]);
    ASSERT_EQ(1u, calls.size());
    EXPECT_TRUE(calls[0]->isTailCall());
    EXPECT_EQ(0u, stack_checks_in(copies[0]));
  }
}

// A debug build keeps a stack frame for every call.
TEST_F(CodegenOptimisationTest, RecursionInADebugBuildChecksTheStack)
{
  std::string src = walk_program("    if n == 0 then 7 else WALK end", "U64");
  TEST_COMPILE(src.c_str());
  auto copies = functions_named("Walker$ref_walk_", ".gc");
  ASSERT_EQ(1u, copies.size());
  EXPECT_NE(nullptr, checked_collecting_call(copies[0]));
}

// The method returns right after these calls, but LLVM can't be sure to make a
// jump of a collecting call.
TEST_F(CodegenOptimisationTest, CallThatCannotBeAJumpChecksTheStack)
{
  opt.release = true;
  struct
  {
    const char* body;
    const char* result;
  } const programs[] = {
    {"    var i: U64 = 0\n"
      "    while i > n do i = i + 1; 5 else WALK end", "U64"},
    {"    var i: U64 = 0\n"
      "    repeat i = i + 1; if n == 0 then break 5 end; continue\n"
      "    until i > n else WALK end", "U64"},
    // The foreign function can have kept the address of `x`.
    {"    var x: U64 = n\n    @keep(addressof x)\n"
      "    if n == 0 then 7 else WALK end", "U64"},
    // No target passes this many arguments in registers.
    {"    if n == 0 then 7 else other(n, a, 1, 2, 3, 4, 5, 6, 7, 8) end\n"
      "  fun ref other(n: U64, a: Array[U64], b: U64, c: U64, d: U64, e: U64,\n"
      "    f': U64, g': U64, h: U64, i: U64): U64\n  =>\n"
      "    Array[U64]\n    walk(n - 1, a) + b + c + d + e + f' + g' + h + i",
      "U64"},
    // Some targets return this tuple in memory that belongs to the caller.
    {"    if n == 0 then (n, n, n, n) else other(n - 1, a) end\n"
      "  fun ref other(n: U64, a: Array[U64]): (U64, U64, U64, U64) =>\n"
      "    Array[U64]\n    if n == 0 then (n, n, n, n) else walk(n, a) end",
      "(U64, U64, U64, U64)"},
    // LLVM would have to return 7 after the jump.
    {"    if n > 0 then other(n - 1, a) end\n    7\n"
      "  fun ref other(n: U64, a: Array[U64]): U64 =>\n"
      "    Array[U64]\n    if n > 0 then walk(n - 1, a) end\n    7", "U64"},
    // The result has to be boxed.
    {"    if n == 0 then None else other(n - 1, a) end\n"
      "  fun ref other(n: U64, a: Array[U64]): U64 =>\n"
      "    Array[U64]\n    walk(n, a)\n    7", "(U64 | None)"},
  };
  for(auto& program : programs)
  {
    SCOPED_TRACE(program.body);
    std::string src = walk_program(program.body, program.result);
    TEST_COMPILE(src.c_str());
    auto copies = functions_named("Walker$ref_walk_", ".gc");
    ASSERT_EQ(1u, copies.size());
    llvm::CallInst* call = checked_collecting_call(copies[0]);
    ASSERT_NE(nullptr, call);
    EXPECT_FALSE(call->isTailCall());
  }
}

// On x86, an argument on the stack has to be there already, and can't be a
// tuple. On Arm, it only has to need no more of the stack than the caller's.
TEST_F(CodegenOptimisationTest, CallWithArgumentsOnTheStackIsAJumpIfTheyFit)
{
  opt.release = true;
  struct
  {
    const char* last;
    const char* args;
    bool x86_64;
  } const programs[] = {
    {"U64", "a, b, c, d, e, f, g, h", true},
    {"U64", "b, c, d, e, f, g, a, h", false},
    {"Array[U64]", "a, b, c, d, e, f, g, h", true},
    {"Array[U64] iso", "a, b, c, d, e, f, g, consume h", true},
    {"Array[U64]", "a, b, c, d, e, f, g, h.>push(1)", true},
    {"(U64, U64)", "a, b, c, d, e, f, g, h", false}};
  for(auto& program : programs)
  {
    SCOPED_TRACE(program.args);
    SCOPED_TRACE(program.last);
    std::string args = program.args;
    std::string params = std::string("(n: U64, a: U64, b: U64, c: U64,\n"
      "    d: U64, e: U64, f: U64, g: U64, h: ") + program.last + "): U64\n"
      "  =>\n"
      "    Array[U64]\n";
    std::string h = program.last[0] == '(' ? "(8, 9)" :
      (program.last[0] == 'A' ? "recover Array[U64] end" : "8");
    std::string src = "actor Main\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) => Walker.walk(n, 1, 2, 3, 4, 5, 6, 7, " + h + ")\n"
      "class Walker\n"
      "  fun ref walk" + params +
      "    if n == 0 then a else other(n - 1, " + args + ") end\n"
      "  fun ref other" + params +
      "    if n == 0 then b else walk(n - 1, " + args + ") end";
    TEST_COMPILE(src.c_str());
    auto copies = functions_named("Walker$ref_walk_", ".gc");
    ASSERT_EQ(1u, copies.size());
    // `n - 1` isn't in a register on i386.
    llvm::Triple triple(opt.triple);
    bool fits = triple.isAArch64() || triple.isARM() ||
      (triple.getArch() == llvm::Triple::x86_64 && program.x86_64);
    if(fits)
    {
      EXPECT_EQ(0u, stack_checks_in(copies[0]));
      auto calls = walker_calls(copies[0]);
      ASSERT_EQ(1u, calls.size());
      EXPECT_TRUE(is_collecting(calls[0]));
      EXPECT_TRUE(calls[0]->isTailCall());
    } else {
      EXPECT_NE(nullptr, checked_collecting_call(copies[0]));
    }
  }
}

// The dispatch is inlined later. The call in it then has to be a jump too.
TEST_F(CodegenOptimisationTest, CallInATailDispatchIsMarkedAsAJump)
{
  opt.release = true;
  // Two methods with the same result, and one that returns nothing. After that
  // one, the dispatch would have to return `None`.
  for(const char* result : {"(String | None)", "None"})
  {
    SCOPED_TRACE(result);
    std::string src = std::string("actor Main\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) => Walker.walk(n, if n > 2 then Deep else Named end)\n"
      "interface Visitor\n"
      "  fun ref step(n: U64, w: Walker): (String | None)\n"
      "class Deep\n"
      "  fun ref step(n: U64, w: Walker): ") + result + " =>\n"
      "    Array[U64]\n"
      "    if n > 0 then w.walk(n - 1, this) end\n"
      "class Named\n"
      "  fun ref step(n: U64, w: Walker): (String | None) => \"x\"\n"
      "class Walker\n"
      "  fun ref walk(n: U64, v: Visitor): (String | None) =>\n"
      "    Array[U64]\n"
      "    v.step(n, this)";
    TEST_COMPILE(src.c_str());
    bool jumps = (std::string(result) != "None") && !is_i386(opt.triple);
    auto dispatches = functions_named("step", ".gc.tail_dispatch");
    ASSERT_EQ(jumps ? 1u : 0u, dispatches.size());
    if(!jumps)
      continue;
    size_t marked = 0;
    for(auto& inst : llvm::instructions(*dispatches[0]))
      if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
        if(call->getAttributes().hasFnAttr(PONY_ATTR_GC_JUMP) &&
          call->isTailCall())
          marked++;
    EXPECT_EQ(1u, marked);
  }
}

// If the copy returned `None`, the return would be more work after the call.
TEST_F(CodegenOptimisationTest, CopyOfAMethodThatReturnsNoneReturnsNothing)
{
  opt.release = true;
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => Walker.walk(n)\n"
    "class Walker\n"
    "  fun ref walk(n: U64) =>\n"
    "    Array[U64]\n"
    "    if n == 9 then return end\n"
    "    if n > 0 then other(n - 1) end\n"
    "  fun ref other(n: U64) =>\n"
    "    Array[U64]\n"
    "    if n > 0 then walk(n - 1) end";
  TEST_COMPILE(src);
  auto copies = functions_named("Walker$ref_walk_", ".gc");
  ASSERT_EQ(1u, copies.size());
  EXPECT_TRUE(copies[0]->getReturnType()->isVoidTy());
  size_t jumps = 0;
  for(auto& inst : llvm::instructions(*copies[0]))
  {
    auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
    if(call != nullptr && call->getCalledFunction() != nullptr &&
      call->getCalledFunction()->getName().starts_with("Walker$ref_other_") &&
      call->isTailCall() && passes_parent_frame(call))
      jumps++;
  }
  bool args_on_stack = is_i386(opt.triple);
  EXPECT_EQ(args_on_stack ? 0u : 1u, jumps);
  // The entry, `return`, and the path without a call. If the call can't be a
  // jump, walk also polls on the path with the call.
  EXPECT_EQ(args_on_stack ? 4u : 3u, polls_in("Walker$ref_walk_", ".gc"));
}

// A call that has to be a jump can't be one if it gets the address of an object
// on the stack.
TEST_F(CodegenOptimisationTest, ObjectThatAJumpGetsStaysOnTheHeap)
{
  const struct
  {
    const char* next;
    bool calls_itself;
    bool gets_the_object;
  } cases[] =
  {
    {"other(n - 1, q)", false, false},
    {"other(n - 1, p)", false, true},
    {"walk(n - 1, q)", true, false},
    {"walk(n - 1, p)", true, true},
  };

  for(const auto& c : cases)
  {
    SCOPED_TRACE(c.next);
    opt.release = true;
    std::string src = std::string("actor Main\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) => Walker.walk(n, Pair(n))\n"
      "class Pair\n"
      "  var a: U64\n"
      "  new create(a': U64) => a = a'\n"
      "class Walker\n"
      "  fun \\noinline\\ ref walk(n: U64, q: Pair box): U64 =>\n"
      "    let p = Pair(n)\n"
      "    use_it(p)\n"
      "    if n == 0 then q.a else ") + c.next + " end\n"
      "  fun \\noinline\\ ref other(n: U64, q: Pair box): U64 => walk(n, q)\n"
      "  fun \\noinline\\ use_it(p: Pair box) => None";
    TEST_COMPILE(src.c_str());
    DO(optimise());
    DO(run_function_attrs());
    DO(run_heap_to_stack());
    auto copies = functions_named("Walker$ref_walk_", ".gc");
    ASSERT_EQ(1u, copies.size());
    size_t on_heap = 0;
    size_t on_stack = 0;
    bool jumps = false;
    for(auto& inst : llvm::instructions(*copies[0]))
    {
      if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
        jumps |= call->isTailCall() &&
          call->getAttributes().hasFnAttr(PONY_ATTR_GC_JUMP);
      auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst);
      if(store == nullptr || store->getValueOperand()->getName() != "Pair$Desc")
        continue;
      if(llvm::isa<llvm::AllocaInst>(store->getPointerOperand()))
        on_stack++;
      else
        on_heap++;
    }
    // On i386, the arguments aren't in registers, so there is no jump to
    // another method. A call that a method makes to itself becomes a loop.
    EXPECT_EQ(c.calls_itself || !is_i386(opt.triple), jumps);
    EXPECT_EQ((jumps && c.gets_the_object) ? 1u : 0u, on_heap);
    EXPECT_EQ((jumps && c.gets_the_object) ? 0u : 1u, on_stack);
  }
}

TEST_F(CodegenOptimisationTest, BranchAfterARecursiveBranchPolls)
{
  opt.release = true;
  // The `else` branch makes garbage after its recursive call.
  std::string src = walk_program("    if (n % 2) == 1 then\n"
    "      WALK\n"
    "    else\n"
    "      if n == 0 then return 0 end\n"
    "      let below = WALK\n"
    "      Array[U64]\n"
    "      below + 1\n"
    "    end", "U64");
  TEST_COMPILE(src.c_str());
  // The entry, `return 0`, and the end of the `else` branch.
  EXPECT_EQ(3u, polls_in("Walker$ref_walk_", ".gc"));
}

TEST_F(CodegenOptimisationTest, UnusedValueThatCannotBeTracedPolls)
{
  // The value of the last `if` is a struct, which the collector can't trace.
  // Nothing uses it.
  const char* src =
    "struct Cell\n"
    "class Walker\n"
    "  let _cell: Cell = Cell\n"
    "  fun ref cell(): Cell => _cell\n"
    "  fun ref walk(n: U64) =>\n"
    "    if n > 0 then walk(n - 1) end\n"
    "    Array[U64]\n"
    "    if n == 3 then cell() else cell() end\n"
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => Walker.walk(n)";
  TEST_COMPILE(src);
  // The entry and each branch of the last `if`.
  EXPECT_EQ(3u, polls_in("Walker$ref_walk_", ".gc"));
}

TEST_F(CodegenOptimisationTest, UnusedLoopAfterARecursiveBranchCompiles)
{
  opt.release = true;
  // A loop whose value isn't used has no LLVM value.
  std::string src = walk_program("    if n > 0 then\n"
    "      let r = WALK\n"
    "      r\n"
    "    else\n"
    "      while f < 3 do\n"
    "        f = f + 1\n"
    "      end\n"
    "    end\n"
    "    7", "U64");
  TEST_COMPILE(src.c_str());
  EXPECT_TRUE(no_poll_after_self_call("Walker$ref_walk_"));
}

TEST_F(CodegenOptimisationTest, DispatchWithoutARecursiveTargetKeepsExitPoll)
{
  // walk recurses, but no method that the last call can run does.
  const char* src =
    "interface Visitor\n"
    "  fun ref step(n: U64): U64\n"
    "class One\n"
    "  fun ref step(n: U64): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n"
    "class Two\n"
    "  fun ref step(n: U64): U64 =>\n"
    "    Array[U64]\n"
    "    n\n"
    "class Walker\n"
    "  fun ref walk(n: U64, v: Visitor): U64 =>\n"
    "    if n > 0 then walk(n - 1, v) end\n"
    "    Array[U64]\n"
    "    v.step(n)\n"
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => Walker.walk(n, if n > 2 then One else Two end)";
  TEST_COMPILE(src);
  EXPECT_EQ(2u, polls_in("Walker$ref_walk_", ".gc"));
  EXPECT_EQ(0u, polls_in("step", "dispatch"));
}

TEST_F(CodegenOptimisationTest, DispatchPollsAfterATargetThatDoesNot)
{
  if(is_i386(opt.triple))
    GTEST_SKIP() << NO_JUMP;
  opt.release = true;
  // walk doesn't poll after the last call, because it can run Deep's step,
  // which polls. The dispatch polls after each of the other two: an ordinary
  // method and a collecting copy that isn't recursive.
  const char* src =
    "interface Visitor\n"
    "  fun ref step(n: U64, w: Walker): Array[U64]\n"
    "class Deep\n"
    "  fun ref step(n: U64, w: Walker): Array[U64] =>\n"
    "    if n == 0 then Array[U64] else w.walk(n - 1, this) end\n"
    "class Loops\n"
    "  fun ref step(n: U64, w: Walker): Array[U64] =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    Array[U64]\n"
    "class Flat\n"
    "  fun ref step(n: U64, w: Walker): Array[U64] => Array[U64]\n"
    "class Walker\n"
    "  fun ref walk(n: U64, v: Visitor): Array[U64] =>\n"
    "    Array[U64]\n"
    "    v.step(n, this)\n"
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    let v: Visitor =\n"
    "      if n > 5 then Deep elseif n > 2 then Loops else Flat end\n"
    "    Walker.walk(n, v)";
  TEST_COMPILE(src);
  EXPECT_EQ(1u, polls_in("Walker$ref_walk_", ".gc"));
  EXPECT_EQ(2u, polls_in("step", ".gc.tail_dispatch"));
}

// The copy of Loops' step returns nothing, and the dispatch returns `None`.
TEST_F(CodegenOptimisationTest, DispatchPollsAfterATargetThatReturnsNothing)
{
  if(is_i386(opt.triple))
    GTEST_SKIP() << NO_JUMP;
  opt.release = true;
  const char* src =
    "interface Visitor\n"
    "  fun ref step(n: U64, w: Walker): (String | None)\n"
    "class Deep\n"
    "  fun ref step(n: U64, w: Walker): (String | None) =>\n"
    "    if n == 0 then None else w.walk(n - 1, this) end\n"
    "class Loops\n"
    "  fun ref step(n: U64, w: Walker) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "class Walker\n"
    "  fun ref walk(n: U64, v: Visitor): (String | None) =>\n"
    "    Array[U64]\n"
    "    v.step(n, this)\n"
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => Walker.walk(n, if n > 2 then Deep else Loops end)";
  TEST_COMPILE(src);
  // After Loops' step.
  EXPECT_EQ(1u, polls_in("step", ".gc.tail_dispatch"));
}

// With five subtypes, one arm calls through the vtable.
TEST_F(CodegenOptimisationTest, DispatchPollsAfterAVtableCall)
{
  if(is_i386(opt.triple))
    GTEST_SKIP() << NO_JUMP;
  opt.release = true;
  const char* src =
    "interface Visitor\n"
    "  fun ref step(n: U64, w: Walker): Array[U64]\n"
    "class Deep\n"
    "  fun ref step(n: U64, w: Walker): Array[U64] =>\n"
    "    if n == 0 then Array[U64] else w.walk(n - 1, this) end\n"
    "class A\n"
    "  fun ref step(n: U64, w: Walker): Array[U64] => Array[U64]\n"
    "class B\n"
    "  fun ref step(n: U64, w: Walker): Array[U64] => Array[U64]\n"
    "class C\n"
    "  fun ref step(n: U64, w: Walker): Array[U64] => Array[U64]\n"
    "class D\n"
    "  fun ref step(n: U64, w: Walker): Array[U64] => Array[U64]\n"
    "class Walker\n"
    "  fun ref walk(n: U64, v: Visitor): Array[U64] =>\n"
    "    Array[U64]\n"
    "    v.step(n, this)\n"
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    let v: Visitor =\n"
    "      if n > 5 then Deep elseif n > 4 then A elseif n > 3 then B\n"
    "      elseif n > 2 then C else D end\n"
    "    Walker.walk(n, v)";
  TEST_COMPILE(src);
  EXPECT_EQ(1u, polls_in("step", ".gc.tail_dispatch"));
}

TEST_F(CodegenOptimisationTest, OnlyADispatchInTailPositionPolls)
{
  // In both programs, walk polls after its last call, so the dispatch doesn't.
  const char* const programs[] = {
    // The call isn't in tail position.
    "interface Visitor\n"
    "  fun ref step(n: U64): U64\n"
    "class Deep\n"
    "  fun ref step(n: U64): U64 =>\n"
    "    Array[U64]\n"
    "    if n == 0 then 0 else step(n - 1) end\n"
    "class Flat\n"
    "  fun ref step(n: U64): U64 =>\n"
    "    Array[U64]\n"
    "    n\n"
    "class Walker\n"
    "  fun ref walk(n: U64, v: Visitor): U64 =>\n"
    "    if n > 0 then walk(n - 1, v) end\n"
    "    let r = v.step(n)\n"
    "    Array[U64]\n"
    "    r\n"
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => Walker.walk(n, if n > 2 then Deep else Flat end)",
    // The call checks for an error after it.
    "interface Visitor\n"
    "  fun ref step(n: U64): U64 ?\n"
    "class Deep\n"
    "  fun ref step(n: U64): U64 ? =>\n"
    "    Array[U64]\n"
    "    if n == 9 then error end\n"
    "    if n == 0 then 0 else step(n - 1)? end\n"
    "class Flat\n"
    "  fun ref step(n: U64): U64 ? =>\n"
    "    Array[U64]\n"
    "    if n == 9 then error end\n"
    "    n\n"
    "class Walker\n"
    "  fun ref walk(n: U64, v: Visitor): U64 =>\n"
    "    if n > 0 then walk(n - 1, v) end\n"
    "    Array[U64]\n"
    "    try v.step(n)? else 0 end\n"
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => Walker.walk(n, if n > 2 then Deep else Flat end)",
  };
  for(auto* src : programs)
  {
    SCOPED_TRACE(src);
    TEST_COMPILE(src);
    EXPECT_FALSE(functions_named("_step_", ".gc.dispatch").empty());
    EXPECT_TRUE(functions_named("_step_", ".gc.tail_dispatch").empty());
    EXPECT_EQ(0u, polls_in("_step_", ".gc.dispatch"));
    EXPECT_LE(2u, polls_in("Walker$ref_walk_", ".gc"));
  }
}

TEST_F(CodegenOptimisationTest, DispatchPollTracesTheDeclaredResultType)
{
  if(is_i386(opt.triple))
    GTEST_SKIP() << NO_JUMP;
  opt.release = true;
  // The collector must not read the fields of an object behind a `tag`: another
  // actor can be changing them. The actor owns an `iso` that a call just
  // returned.
  struct
  {
    const char* result;
    uint64_t mode;
  } const programs[] = {{"(Shared tag | None)", PONY_TRACE_OPAQUE},
    {"(Shared iso^ | None)", PONY_TRACE_MUTABLE},
    {"(Shared iso | None)", PONY_TRACE_MUTABLE}};
  for(auto& program : programs)
  {
    SCOPED_TRACE(program.result);
    std::string result(program.result);
    std::string src = "class Shared\n"
      "  var items: Array[U64] = Array[U64]\n"
      "interface Visitor\n"
      "  fun ref step(n: U64, w: Walker): " + result + "\n"
      "class Deep\n"
      "  fun ref step(n: U64, w: Walker): " + result + " =>\n"
      "    if n == 0 then None else w.walk(n - 1, this) end\n"
      "class Flat\n"
      "  fun ref step(n: U64, w: Walker): " + result + " =>\n"
      "    Array[U64]\n"
      "    None\n"
      "class Walker\n"
      "  fun ref walk(n: U64, v: Visitor): " + result + " =>\n"
      "    Array[U64]\n"
      "    v.step(n, this)\n"
      "actor Main\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) => Walker.walk(n, if n > 2 then Deep else Flat end)";
    TEST_COMPILE(src.c_str());
    auto dispatches = functions_named("_step_", ".gc.tail_dispatch");
    ASSERT_EQ(1u, dispatches.size());
    EXPECT_EQ(1u, polls_in("_step_", ".gc.tail_dispatch"));
    std::vector<uint64_t> modes;
    for(auto& block : *dispatches[0])
      DO(add_root_trace_modes(block, modes));
    EXPECT_LE(1u, modes.size());
    for(uint64_t mode : modes)
      EXPECT_EQ(program.mode, mode);
  }
}

TEST_F(CodegenOptimisationTest, UnreadLocalThatCannotBeTracedKeepsExitPoll)
{
  // A poll in the branches of the last `if` couldn't trace a struct.
  const char* src =
    "struct Info\n"
    "class Walker\n"
    "  fun ref walk(n: U64): U64 =>\n"
    "    if n > 0 then walk(n - 1) end\n"
    "    Array[U64]\n"
    "    let s = if n > 5 then Info else Info end\n"
    "    n\n"
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => Walker.walk(n)";
  TEST_COMPILE(src);
  EXPECT_EQ(2u, polls_in("Walker$ref_walk_", ".gc"));
}

TEST_F(CodegenOptimisationTest, DiscardedResultThatCannotBeTracedKeepsExitPoll)
{
  // Neither the copy of step nor a dispatch polls before it returns a
  // Pointer[None].
  const char* src =
    "class Walker\n"
    "  fun ref step(n: U64, p: Pointer[None]): Pointer[None] =>\n"
    "    Array[U64]\n"
    "    if n == 0 then return p end\n"
    "    walk(n - 1)\n"
    "    p\n"
    "  fun ref walk(n: U64): U64 =>\n"
    "    Array[U64]\n"
    "    let p = step(n, Pointer[None])\n"
    "    7\n"
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => Walker.walk(n)";
  TEST_COMPILE(src);
  EXPECT_EQ(2u, polls_in("Walker$ref_walk_", ".gc"));
}

TEST_F(CodegenOptimisationTest, LoopWithARecursiveElseClausePollsAtTheEnd)
{
  // If the loop runs, the `else` clause doesn't, and the loop body makes
  // garbage after its recursive call.
  std::string src = walk_program("    var i: U64 = n\n"
    "    while i > 0 do\n"
    "      i = 0\n"
    "      WALK\n"
    "      Array[U64]\n"
    "      i\n"
    "    else\n"
    "      WALK\n"
    "    end", "U64");
  TEST_COMPILE(src.c_str());
  // The entry, the top of the loop, and the end.
  EXPECT_EQ(3u, polls_in("Walker$ref_walk_", ".gc"));
}

TEST_F(CodegenOptimisationTest, MutualTailRecursionPassesNoFrame)
{
  opt.release = true;
  const char* src =
    "primitive Ping\n"
    "  fun apply(n: U64, s: String): U64 =>\n"
    "    Array[U64]\n"
    "    if n == 0 then 0 else Pong(n - 1, s) end\n"
    "primitive Pong\n"
    "  fun apply(n: U64, s: String): U64 =>\n"
    "    Array[U64]\n"
    "    if n == 0 then 0 else Ping(n - 1, s) end\n"
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) => Ping(n, \"\")";
  TEST_COMPILE(src);
  bool jumps = !is_i386(opt.triple);
  for(const char* name : {"Ping$val_apply_", "Pong$val_apply_"})
  {
    SCOPED_TRACE(name);
    auto copies = functions_named(name, ".gc");
    ASSERT_EQ(1u, copies.size());
    size_t calls = 0;
    for(auto* copy : copies)
    {
      for(auto& inst : llvm::instructions(*copy))
      {
        auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
        if(call == nullptr || call->getCalledFunction() == nullptr ||
          !call->getCalledFunction()->getName().ends_with(".gc"))
          continue;
        calls++;
        EXPECT_EQ(jumps, call->isTailCall());
        EXPECT_TRUE(passes_parent_frame(call));
      }
    }
    EXPECT_EQ(1u, calls);
  }
}

TEST_F(CodegenOptimisationTest, DispatchTailCallToRecursiveSkipsExitPoll)
{
  if(!llvm::Triple(opt.triple).isArch64Bit())
    GTEST_SKIP() << NO_JUMP;
  opt.release = true;
  // Every step that the call can reach is recursive and polls before it
  // returns, also Other's, which isn't in a call cycle with walk. So walk needs
  // no exit poll. With one, LLVM couldn't turn the call into a jump, and walk
  // and Back's step would need stack for every level.
  const char* src =
    "actor Main\n"
    "  var _v: Visitor ref = Back\n"
    "  new create(env: Env) =>\n"
    "    run(3)\n"
    "    swap()\n"
    "  be swap() => _v = Other\n"
    "  be run(n: U64) => walk(n)\n"
    "  fun ref walk(n: U64): U64 =>\n"
    "    if n == 0 then return 0 end\n"
    "    Array[U64]\n"
    "    _v.step(this, n - 1)\n"
    "interface Visitor\n"
    "  fun ref step(main: Main ref, n: U64): U64\n"
    "class Back\n"
    "  fun ref step(main: Main ref, n: U64): U64 =>\n"
    "    Array[U64]\n"
    "    main.walk(n)\n"
    "class Other\n"
    "  fun ref step(main: Main ref, n: U64): U64 =>\n"
    "    if n == 0 then return 0 end\n"
    "    Array[U64]\n"
    "    step(main, n - 1)";
  TEST_COMPILE(src);
  // Entry and `return 0`.
  EXPECT_EQ(2u, polls_in("Main$ref_walk_", ".gc"));
}

TEST_F(CodegenOptimisationTest, NestedReturnedBranchesPollOnce)
{
  opt.release = true;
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
  EXPECT_EQ(3u, polls_in("Main$ref_walk_", ".gc"));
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
  for(const char* method : {"Main$ref_count_", "Main$ref_look_",
    "Walker$ref_walk_", "P$val_spin_", "First$ref_spin_", "Second$ref_spin_"})
  {
    SCOPED_TRACE(method);
    EXPECT_TRUE(has_copy(method));
  }
  auto copies = functions_named("", ".gc");
  size_t checked = 0;
  for(auto* copy : copies)
  {
    SCOPED_TRACE(copy->getName().str());
    ASSERT_TRUE(copy->hasFnAttribute(PONY_ATTR_GC_ORIGINAL));
    EXPECT_TRUE(copy->hasFnAttribute(PONY_ATTR_GC_COLLECTING));
    auto* ordinary = module->getFunction(
      copy->getFnAttribute(PONY_ATTR_GC_ORIGINAL).getValueAsString());
    ASSERT_NE(nullptr, ordinary);
    EXPECT_FALSE(ordinary->hasFnAttribute(PONY_ATTR_GC_COLLECTING));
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
  auto dispatchers = functions_named("$ref_spin_", ".gc.dispatch");
  ASSERT_FALSE(dispatchers.empty());
  for(auto* dispatch : dispatchers)
  {
    EXPECT_TRUE(dispatch->hasFnAttribute(PONY_ATTR_GC_COLLECTING));
    size_t targets = 0;
    for(auto& block : *dispatch)
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
        {
          // Each subtype has a collecting copy.
          ASSERT_NE(nullptr, call->getCalledFunction());
          if(call->getCalledFunction()->getName().ends_with(".gc"))
          {
            targets++;
            EXPECT_EQ(call->getCalledFunction()->arg_size(),
              dispatch->arg_size());
          }
        }
    EXPECT_EQ(2u, targets);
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
  auto copies = functions_named("Main$ref_walk_", ".gc");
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
      else if(call->getFunction()->getName().starts_with("Main$tag_run"))
        from_behavior |= call->hasMetadata(frame_kind);
    }
  EXPECT_TRUE(from_behavior);
  EXPECT_TRUE(from_copy);
}

TEST_F(CodegenOptimisationTest, CallerFrameTagsRecordsAndBorrows)
{
  std::string src = frame_map_source(3);
  opt.release = true;
  TEST_COMPILE(src.c_str());
  auto copies = functions_named("Main$ref_walk_", ".gc");
  ASSERT_EQ(1u, copies.size());
  unsigned frame_kind = frame_metadata_kind();
  size_t tagged_records = 0;
  for(auto* user : copies[0]->users())
  {
    auto* call = llvm::dyn_cast<llvm::CallInst>(user);
    if(call == nullptr || !call->hasMetadata(frame_kind))
      continue;
    auto* record = llvm::dyn_cast<llvm::CallInst>(
      call->getArgOperand(call->arg_size() - 1));
    ASSERT_NE(nullptr, record);
    EXPECT_TRUE(pony::isGcRecord(*record));
    EXPECT_TRUE(record->getAttributes().hasFnAttr(PONY_ATTR_GC_RECORD));
    tagged_records++;
    size_t borrowed_roots = 0;
    for(auto& inst : llvm::instructions(call->getFunction()))
      if(auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst))
        if(auto* root = llvm::dyn_cast<llvm::CallInst>(
          store->getValueOperand()))
          borrowed_roots += pony::isGcRootBorrow(*root) &&
            (store->getPointerOperand()->stripInBoundsOffsets() ==
              record->getArgOperand(0)) ? 1 : 0;
    EXPECT_LT(0u, borrowed_roots);
  }
  EXPECT_EQ(2u, tagged_records);
}

TEST_F(CodegenOptimisationTest, SevenParameterCopyRequestsNoNativeFrameMap)
{
  std::string src = frame_map_source(4);
  opt.release = true;
  TEST_COMPILE(src.c_str());
  auto copies = functions_named("Main$ref_walk_", ".gc");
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
      } else if(call->getFunction()->getName().starts_with("Main$tag_run")) {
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
  auto callers = functions_named("Main$ref_walk_", ".gc");
  auto callees = functions_named("Main$ref_small_", ".gc");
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
  auto copies = functions_named("Main$ref__descend_", ".gc");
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
  auto copies = functions_named("Main$ref_walk_", ".gc");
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

TEST_F(CodegenOptimisationTest, RedirectedCallEliminatesDeadFrameAfterPostLink)
{
  struct RedirectCase
  {
    const char* name;
    const char* src;
    const char* callee_part;
    Modules modules;
    bool expect_pre_link_alloc;
  };
  const RedirectCase cases[] = {
    {"early_redirect",
      "class _Box\n"
      "  var x: U64 = 0\n"
      "actor Main\n"
      "  var saved: (_Box | None) = None\n"
      "  var out: U64 = 0\n"
      "  new create(env: Env) => run(3, true)\n"
      "  be run(n: U64, flag: Bool) =>\n"
      "    let keep: _Box = _Box\n"
      "    let r = if flag then fib(n) else fib(n + 1) end\n"
      "    saved = keep\n"
      "    out = r\n"
      "  fun \\noinline\\ fib(n: U64): U64 =>\n"
      "    if n < 2 then n else fib(n - 1) + fib(n - 2) end",
      "fib", Modules::main, false},
    // Late redirect needs Modules::all so None$val_create_o in step's
    // while-else branch is defined and provably allocation-free.
    {"late_redirect",
      "class _Box\n"
      "  var x: U64 = 0\n"
      "  new create(v: U64) => x = v\n"
      "actor Main\n"
      "  var saved: (_Box | None) = None\n"
      "  var out: U64 = 0\n"
      "  new create(env: Env) => run(3)\n"
      "  be run(n: U64) =>\n"
      "    let keep: _Box = _Box(n)\n"
      "    let r = step(n)\n"
      "    saved = keep\n"
      "    out = r\n"
      "  fun \\noinline\\ ref step(n: U64): U64 =>\n"
      "    let tmp = _Box(n)\n"
      "    var i: U64 = 0\n"
      "    var s: U64 = 0\n"
      "    while i < n do\n"
      "      s = s + tmp.x\n"
      "      i = i + 1\n"
      "    end\n"
      "    s",
      "_step_", Modules::all, true},
  };
  for(const RedirectCase& c : cases)
  {
    SCOPED_TRACE(c.name);
    auto prepare = [&](llvm::Module& m)
    {
      bool saw_record = false;
      bool saw_tracer = false;
      bool callee_allocates = false;
      for(auto& f : m)
      {
        if(f.getName().contains("gc_trace_frame"))
        {
          // optimise() promotes every function to external linkage; restore
          // the private linkage that gengc.c emits for gc_trace_frame helpers.
          f.setLinkage(llvm::GlobalValue::PrivateLinkage);
          saw_tracer = true;
        }
        if(f.getName().starts_with("Main$tag_run") &&
          !f.getName().ends_with("__send"))
        {
          for(auto& bb : f)
            for(auto& inst : bb)
              if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
                saw_record |= pony::isGcRecord(*call);
        }
        if(c.expect_pre_link_alloc &&
          f.getName().contains(c.callee_part) &&
          !f.getName().ends_with(".gc"))
        {
          for(auto& bb : f)
            for(auto& inst : bb)
              if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
                if(auto* callee = call->getCalledFunction())
                  callee_allocates |= pony::isAllocationFunction(callee);
        }
      }
      EXPECT_TRUE(saw_record);
      EXPECT_TRUE(saw_tracer);
      if(c.expect_pre_link_alloc)
        EXPECT_TRUE(callee_allocates);
    };
    DO(post_link(c.src, [&](llvm::Module& m, Lto)
    {
      llvm::Function* run = nullptr;
      for(auto& f : m)
      {
        EXPECT_FALSE(f.getName().contains("gc_trace_frame"))
          << f.getName().str();
        if(f.getName().starts_with("Main$tag_run") &&
          !f.getName().ends_with("__send"))
        {
          ASSERT_EQ(nullptr, run);
          run = &f;
        }
      }
      ASSERT_NE(nullptr, run);
      bool saw_ordinary_callee = false;
      for(auto& bb : *run)
      {
        for(auto& inst : bb)
        {
          EXPECT_FALSE(llvm::isa<llvm::AllocaInst>(&inst));
          if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
          {
            EXPECT_FALSE(pony::isGcRecord(*call));
            if(auto* callee = call->getCalledFunction())
            {
              EXPECT_FALSE(callee->getName().ends_with(".gc"))
                << callee->getName().str();
              if(callee->getName().contains(c.callee_part))
                saw_ordinary_callee = true;
            }
          }
        }
      }
      EXPECT_TRUE(saw_ordinary_callee);
    }, RootCopies::made, c.modules, prepare));
  }
}

#endif

TEST_F(CodegenOptimisationTest,
  PostLinkInlinesACopyThatStopsAllocatingInHeapToStack)
{
  // The iterator of the `for` loop is an allocation until HeapToStack runs.
  // Then `sum` never allocates, so its collecting copy needs no poll, and the
  // call needs no frame record. Only the poll of the loop in `run` is left. The
  // record goes before the loop passes, not in the last OptimizeGcCalls. ponyc
  // makes a GC frame record call only on 64-bit x86 Linux, so only there does
  // the test show when the record goes.
  const char* src =
    "class Summer\n"
    "  fun ref sum(a: Array[U64]): U64 =>\n"
    "    var s: U64 = 0\n"
    "    for v in a.values() do s = s + v end\n"
    "    s\n"
    "actor Main\n"
    "  var out: U64 = 0\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    let summer: Summer ref = Summer\n"
    "    let a = Array[U64].init(3, 8)\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      let x = summer.sum(a)\n"
    "      out = out + x\n"
    "      i = i + 1\n"
    "    end\n";
  set_builtin(nullptr);
  auto inspect = [&](llvm::Module& module, Lto)
  {
    EXPECT_EQ(0u, late_records);
    size_t runs = 0;
    for(auto& function : module)
    {
      if(function.isDeclaration() ||
        !function.getName().starts_with("Main$tag_run_"))
        continue;
      size_t polls = 0;
      for(auto& inst : llvm::instructions(function))
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
        if(call == nullptr)
          continue;
        EXPECT_FALSE(call->getAttributes().hasFnAttr(PONY_ATTR_GC_RECORD));
        if(call->getCalledFunction() == nullptr)
          continue;
        llvm::StringRef callee = call->getCalledFunction()->getName();
        EXPECT_FALSE(callee.starts_with("Summer$")) << callee.str();
        polls += callee == "ponyint_gc_poll";
      }
      if(polls == 0)
        continue;
      runs++;
      EXPECT_EQ(1u, polls);
    }
    EXPECT_EQ(1u, runs);
  };
  auto prepare = [](llvm::Module& module)
  {
#if defined(PLATFORM_IS_LINUX) && defined(__x86_64__) && !defined(__ILP32__)
    EXPECT_LT(0u, count_gc_records(module));
#else
    (void)module;
#endif
  };
  DO(post_link(src, inspect, RootCopies::made, Modules::all, prepare));
}

TEST_F(CodegenOptimisationTest, MergeFunctionsPreservesGcPairsAndRedirects)
{
  struct MergeRedirectCase
  {
    const char* name;
    const char* src;
    size_t min_pairs;
    size_t min_merged_thunks;
  };
  const MergeRedirectCase cases[] = {
    {"acc_and_holder",
      "interface val Addable[A: Addable[A] val]\n"
      "  fun add(a: A): A\n"
      "class Acc[A: Addable[A] val]\n"
      "  let _x: A\n"
      "  new create(x: A) => _x = x\n"
      "  fun \\noinline\\ pair(n: U64): (A, A) =>\n"
      "    var a = _x\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      a = a + _x\n"
      "      i = i + 1\n"
      "    end\n"
      "    (a, _x)\n"
      "class Holder[A: Any val]\n"
      "  let _x: A\n"
      "  new create(x: A) => _x = x\n"
      "  fun next(i: U64): U64 => i + 1\n"
      "  fun \\noinline\\ get(n: U64): A =>\n"
      "    var i: U64 = 0\n"
      "    var r = _x\n"
      "    while i < n do\n"
      "      r = _x\n"
      "      i = next(i)\n"
      "    end\n"
      "    r\n"
      "actor Main\n"
      "  var _u: U64 = 0\n"
      "  var _s: I64 = 0\n"
      "  var _h: String = \"\"\n"
      "  var _l: USize = 0\n"
      "  new create(env: Env) => go(3)\n"
      "  be go(n: U64) =>\n"
      "    let u = Acc[U64](3).pair(n)\n"
      "    let s = Acc[I64](5).pair(n)\n"
      "    let h = Holder[String](\"x\").get(n)\n"
      "    let l = Holder[USize](7).get(n)\n"
      "    _u = u._1\n"
      "    _s = s._1\n"
      "    _h = h\n"
      "    _l = l",
      4u, 2u},
    {"distinct_gc_copies_and_param_attrs",
      "primitive PairOps\n"
      "  fun next(i: U64): U64 => i + 1\n"
      "  fun \\noinline\\ pair_u(n: U64): (U64, U64) =>\n"
      "    var a: U64 = 3\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      a = a + 3\n"
      "      i = next(i)\n"
      "    end\n"
      "    (a, 3)\n"
      "  fun \\noinline\\ pair_i(n: U64): (I64, I64) =>\n"
      "    var a: I64 = 3\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      a = a + 3\n"
      "      i = next(i)\n"
      "    end\n"
      "    (a, 3)\n"
      "  fun \\noinline\\ id_str(n: U64, x: String, y: String): String =>\n"
      "    var r = x\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      r = if (i and 1) == 0 then x else y end\n"
      "      i = next(i)\n"
      "    end\n"
      "    r\n"
      "  fun \\noinline\\ id_usize(n: U64, x: USize, y: USize): USize =>\n"
      "    var r = x\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      r = if (i and 1) == 0 then x else y end\n"
      "      i = next(i)\n"
      "    end\n"
      "    r\n"
      "actor Main\n"
      "  var _u: U64 = 0\n"
      "  var _s: I64 = 0\n"
      "  var _h: String = \"\"\n"
      "  var _l: USize = 0\n"
      "  new create(env: Env) => go(3)\n"
      "  be go(n: U64) =>\n"
      "    let u = PairOps.pair_u(n)\n"
      "    let s = PairOps.pair_i(n)\n"
      "    let h = PairOps.id_str(n, \"x\", \"y\")\n"
      "    let l = PairOps.id_usize(n, 7, 9)\n"
      "    _u = u._1\n"
      "    _s = s._1\n"
      "    _h = h\n"
      "    _l = l",
      4u, 1u},
  };
  for(const MergeRedirectCase& c : cases)
  {
    SCOPED_TRACE(c.name);
    auto prepare = [&](llvm::Module& m)
    {
      size_t pair_count = 0;
      size_t merged_thunks = 0;
      llvm::SmallPtrSet<llvm::Function*, 8> seen_copies;
      for(auto& global : m.globals())
      {
        if(global.getMetadata(PONY_MD_GC_PAIRS) == nullptr ||
          !global.hasInitializer())
          continue;
        auto* pairs = llvm::dyn_cast<llvm::ConstantArray>(
          global.getInitializer());
        ASSERT_NE(nullptr, pairs);
        for(unsigned i = 0; i + 1 < pairs->getNumOperands(); i += 2)
        {
          auto* ordinary = llvm::dyn_cast<llvm::Function>(
            pairs->getOperand(i));
          auto* collecting = llvm::dyn_cast<llvm::Function>(
            pairs->getOperand(i + 1));
          ASSERT_NE(nullptr, ordinary);
          ASSERT_NE(nullptr, collecting);
          EXPECT_TRUE(seen_copies.insert(collecting).second)
            << collecting->getName().str();
          EXPECT_FALSE(collecting->hasFnAttribute(PONY_ATTR_GC_ORIGINAL));
          EXPECT_EQ(ordinary->arg_size() + 1, collecting->arg_size());
          EXPECT_EQ(ordinary->getReturnType(), collecting->getReturnType())
            << ordinary->getName().str() << " vs "
            << collecting->getName().str();
          for(unsigned a = 0; a < ordinary->arg_size(); a++)
            EXPECT_EQ(ordinary->getArg(a)->getType(),
              collecting->getArg(a)->getType());
          if(ordinary->size() == 1)
          {
            for(auto& inst : ordinary->getEntryBlock())
            {
              if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
              {
                if(call->isTailCall())
                {
                  merged_thunks++;
                  break;
                }
              }
            }
          }
          pair_count++;
        }
      }
      EXPECT_GE(pair_count, c.min_pairs);
      EXPECT_GE(merged_thunks, c.min_merged_thunks);
    };
    DO(post_link(c.src, [](llvm::Module& m, Lto)
    {
      llvm::Function* go = nullptr;
      for(auto& f : m)
      {
        if(f.getName().starts_with("Main$tag_go") &&
          !f.getName().ends_with("__send"))
        {
          ASSERT_EQ(nullptr, go);
          go = &f;
        }
      }
      ASSERT_NE(nullptr, go);
      size_t ordinary_calls = 0;
      for(auto& bb : *go)
      {
        for(auto& inst : bb)
        {
          if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
          {
            auto* callee = llvm::dyn_cast<llvm::Function>(
              call->getCalledOperand());
            if(callee == nullptr)
              continue;
            EXPECT_FALSE(callee->getName().ends_with(".gc"))
              << callee->getName().str();
            if(callee->getName().contains("_pair_") ||
              callee->getName().contains("_get_") ||
              callee->getName().contains("_id_"))
              ordinary_calls++;
          }
        }
      }
      EXPECT_EQ(4u, ordinary_calls);
    }, RootCopies::made, Modules::all, prepare));
  }
}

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
  for(auto* fn : functions_named("Main$tag_create_", ""))
    for(auto& block : *fn)
      for(auto& inst : block)
        if(is_poll(inst))
        {
          fieldless++;
          EXPECT_TRUE(polls_scheduler_ctx(inst)) << fn->getName().str();
        }
  EXPECT_LT(0u, fieldless);
  ASSERT_FALSE(functions_named("Other$tag_create_", "").empty());
  EXPECT_EQ(0u, polls_in("Other$tag_create_", ""));
}

TEST_F(CodegenOptimisationTest, ClassConstructorsNeverPoll)
{
  // The constructor's loop allocates on each iteration, as a loop in a method
  // that polls does. The constructor also calls a method that has a collecting
  // copy, which the behavior calls.
  const char* src =
    "class Builder\n"
    "  var _last: Array[U64] = Array[U64]\n"
    "  new create(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      _last = Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    _last = make(n)\n"
    "  fun ref make(n: U64): Array[U64] =>\n"
    "    var a = Array[U64]\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      a = Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    a\n"
    "actor Main\n"
    "  new create(env: Env) => go()\n"
    "  be go() => Builder(3).make(2)";
  TEST_COMPILE(src);
  ASSERT_TRUE(has_copy("Builder$ref_make_"));
  // Whether `fn` calls a collecting copy, whose name ends in ".gc".
  auto calls_a_copy = [](llvm::Function* fn)
  {
    for(auto& block : *fn)
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(call->getCalledFunction() != nullptr &&
            call->getCalledFunction()->getName().ends_with(".gc"))
            return true;
    return false;
  };
  bool behavior_calls_a_copy = false;
  for(auto* fn : functions_named("Main$tag_go_", ""))
    behavior_calls_a_copy |= calls_a_copy(fn);
  EXPECT_TRUE(behavior_calls_a_copy);
  auto constructors = functions_named("Builder$ref_create_", "");
  ASSERT_FALSE(constructors.empty());
  EXPECT_EQ(0u, polls_in("Builder$ref_create_", ""));
  EXPECT_FALSE(has_copy("Builder$ref_create_"));
  for(auto* fn : constructors)
    EXPECT_FALSE(calls_a_copy(fn)) << fn->getName().str();
}

TEST_F(CodegenOptimisationTest,
  CollectsAfterAStatementWhoseSubExpressionLocalEnded)
{
  // `z` ends with its sub-expression, so the statement that declares it
  // doesn't stop the later call from running a collecting copy.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => go()\n"
    "  be go() =>\n"
    "    let a = (let z = Array[U64]; z)\n"
    "    fill()\n"
    "    a.push(1)\n"
    "  fun fill() =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end";
  TEST_COMPILE(src);
  ASSERT_TRUE(has_copy("_fill_"));
  bool behavior_calls_a_copy = false;
  for(auto* fn : functions_named("Main$tag_go_", ""))
    for(auto& block : *fn)
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(call->getCalledFunction() != nullptr &&
            call->getCalledFunction()->getName().ends_with(".gc"))
            behavior_calls_a_copy = true;
  EXPECT_TRUE(behavior_calls_a_copy);
}

TEST_F(CodegenOptimisationTest, ComputesConstructorArgumentsBeforeTheAllocation)
{
  // HeapToStack::canStackAlloc relies on this order: no code that computes an
  // argument runs between a constructor's allocation and the call to the
  // constructor.
  const char* src =
    "class C\n"
    "  var a: Array[U64]\n"
    "  new create(a': Array[U64]) => a = a'\n"
    "actor Main\n"
    "  var _last: (C | None) = None\n"
    "  new create(env: Env) => go()\n"
    "  be go() => _last = C(make())\n"
    "  fun ref make(): Array[U64] => Array[U64]";
  TEST_COMPILE(src);
  llvm::Function* handler = nullptr;
  for(auto* fn : functions_named("Main$tag_go_", ""))
    if(!fn->getName().ends_with("__send"))
      handler = fn;
  ASSERT_NE(nullptr, handler);
  llvm::Instruction* make = nullptr;
  llvm::Instruction* allocation = nullptr;
  for(auto& block : *handler)
    for(auto& inst : block)
    {
      if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
        if(call->getCalledFunction() != nullptr &&
          call->getCalledFunction()->getName().contains("Main$ref_make_"))
          make = call;
      if(auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst))
        if(store->getValueOperand()->getName() == "C$Desc")
          allocation = llvm::dyn_cast<llvm::Instruction>(
            store->getPointerOperand());
    }
  ASSERT_NE(nullptr, make);
  ASSERT_NE(nullptr, allocation);
  llvm::DominatorTree tree(*handler);
  EXPECT_TRUE(tree.dominates(make, allocation));
}

TEST_F(CodegenOptimisationTest,
  ComputesOmittedConstructorDefaultBeforeTheAllocation)
{
  // Omitted constructor defaults run before object allocation, preserving
  // HeapToStack::canStackAlloc and GC safety.
  const char* src =
    "primitive Helper\n"
    "  fun make(): Array[U64] => Array[U64]\n"
    "class C\n"
    "  var a: Array[U64]\n"
    "  var b: U64\n"
    "  new create(a': Array[U64] = Helper.make(), b': U64 = 0) =>\n"
    "    a = a'\n"
    "    b = b'\n"
    "actor Main\n"
    "  var _last: (C | None) = None\n"
    "  new create(env: Env) => go()\n"
    "  be go() => _last = C(where b' = 1)";
  TEST_COMPILE(src);
  llvm::Function* handler = nullptr;
  for(auto* fn : functions_named("Main$tag_go_", ""))
    if(!fn->getName().ends_with("__send"))
      handler = fn;
  ASSERT_NE(nullptr, handler);
  llvm::Instruction* make = nullptr;
  llvm::Instruction* allocation = nullptr;
  for(auto& block : *handler)
    for(auto& inst : block)
    {
      if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
        if(call->getCalledFunction() != nullptr &&
          call->getCalledFunction()->getName().contains("Helper$val_make_"))
          make = call;
      if(auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst))
        if(store->getValueOperand()->getName() == "C$Desc")
          allocation = llvm::dyn_cast<llvm::Instruction>(
            store->getPointerOperand());
    }
  ASSERT_NE(nullptr, make);
  ASSERT_NE(nullptr, allocation);
  llvm::DominatorTree tree(*handler);
  EXPECT_TRUE(tree.dominates(make, allocation));
}

TEST_F(CodegenOptimisationTest, ReorderedWhereSecondArgRootsTheFirst)
{
  // In sink(where b = make(), a = poll()), `b` leaves a live temporary before
  // `a` (parameter index 0, evaluated second) runs.
  const char* src =
    "actor Main\n"
    "  var _last: (Array[U64] | None) = None\n"
    "  new create(env: Env) => go(); warmup()\n"
    "  be warmup() => poll()\n"
    "  be go() => sink(where b = make(), a = poll())\n"
    "  fun ref sink(a: U64, b: Array[U64]) => _last = b\n"
    "  fun make(): Array[U64] => Array[U64]\n"
    "  fun poll(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i";
  TEST_COMPILE(src);
  ASSERT_TRUE(has_copy("_poll_"));
  EXPECT_EQ((std::vector<size_t>{1}), roots_of_calls("Main$tag_go_"));
}

TEST_F(CodegenOptimisationTest, ReorderedWhereFirstArgCollects)
{
  // In sink(where b = poll(), a = make()), `b` is the first evaluated argument,
  // so no temporary is live when it collects.
  const char* src =
    "actor Main\n"
    "  var _last: (Array[U64] | None) = None\n"
    "  new create(env: Env) => go()\n"
    "  be go() => sink(where b = poll(), a = make())\n"
    "  fun ref sink(a: Array[U64], b: U64) => _last = a\n"
    "  fun make(): Array[U64] => Array[U64]\n"
    "  fun poll(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i";
  TEST_COMPILE(src);
  ASSERT_TRUE(has_copy("_poll_"));
  bool behavior_calls_a_copy = false;
  for(auto* fn : functions_named("Main$tag_go_", ""))
    for(auto& block : *fn)
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(call->getCalledFunction() != nullptr &&
            call->getCalledFunction()->getName().ends_with(".gc"))
            behavior_calls_a_copy = true;
  EXPECT_TRUE(behavior_calls_a_copy);
}

// A program with `levels` default arguments that each make a call through a
// trait, which runs the next one.
static std::string nested_defaults_program(int levels)
{
  std::string pick = "primitive Pick\n";
  std::string types;

  for(int i = 0; i <= levels; i++)
  {
    std::string n = std::to_string(i);
    std::string next = (i < levels) ?
      "Pick.t" + std::to_string(i + 1) + "(1).f()" : "1";
    pick += "  fun \\noinline\\ t" + n + "(n: I32): T" + n + " =>\n"
      "    if @pony_get_exitcode() == n then A" + n + " else B" + n + " end\n";
    types += "trait val T" + n + "\n  fun f(x: U64 = 0): U64\n";

    for(const char* name : {"A", "B"})
    {
      types += "primitive " + (name + n) + " is T" + n + "\n"
        "  fun f(x: U64 = " + next + "): U64 => x + 3\n";
    }
  }

  return "use @pony_get_exitcode[I32]()\n" + pick + types +
    "actor Main\n"
    "  var _x: U64 = 0\n"
    "  new create(env: Env) => _x = Pick.t0(1).f()\n";
}

TEST_F(CodegenOptimisationTest, NestedOmittedDefaultsDoNotMultiplyTheCode)
{
  size_t sizes[2];

  for(size_t i = 0; i < 2; i++)
  {
    TearDown();
    SetUp();
    opt.release = true;
    std::string src = nested_defaults_program((i == 0) ? 4 : 8);
    TEST_COMPILE(src.c_str());
    optimise();
    sizes[i] = llvm::unwrap(compile->module)->getInstructionCount();
  }

  // If each level had a copy of the next one for each class, this would be a
  // factor of 16.
  EXPECT_LT(sizes[1], 3 * sizes[0]) << sizes[0];
}

TEST_F(CodegenOptimisationTest, OmittedDefaultArgOfDispatchedCallCollects)
{
  // The method that runs is known only at run time, and its default argument
  // runs in the dispatch, after the receiver and the written argument. Both are
  // roots while it runs. Nothing is left to keep when the method itself runs.
  const char* src =
    "primitive Helper\n"
    "  fun poll(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n"
    "trait Sink\n"
    "  fun ref sink(a: Array[U64], b: U64 = 0): U64\n"
    "class One is Sink\n"
    "  fun ref sink(a: Array[U64], b: U64 = Helper.poll()): U64 =>\n"
    "    Helper.poll() + b\n"
    "class Two is Sink\n"
    "  fun ref sink(a: Array[U64], b: U64 = Helper.poll() + 1): U64 =>\n"
    "    Helper.poll() + b\n"
    "actor Main\n"
    "  var _sink: Sink = One\n"
    "  new create(env: Env) => go(); warmup()\n"
    "  be warmup() => _sink = Two; Helper.poll()\n"
    "  be go() => let x = _sink.sink(Array[U64])";
  TEST_COMPILE(src);
  ASSERT_TRUE(has_copy("$$d1"));
  EXPECT_EQ((std::vector<size_t>{2, 0, 2, 0}),
    roots_of_calls("sink", ".gc.dispatch"));
}

TEST_F(CodegenOptimisationTest, DispatchCollectsOnlyInADefaultArg)
{
  // Neither method can collect, but the method that evaluates One's second
  // default argument can. While it runs, the receiver and the array of the
  // first default argument are roots.
  const char* src =
    "primitive Helper\n"
    "  fun poll(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n"
    "trait Sink\n"
    "  fun ref sink(a: Array[U64] = Array[U64], b: U64 = 0): U64\n"
    "class One is Sink\n"
    "  fun ref sink(a: Array[U64] = Array[U64], b: U64 = Helper.poll()): U64\n"
    "  =>\n"
    "    b\n"
    "class Two is Sink\n"
    "  fun ref sink(a: Array[U64] = Array[U64], b: U64 = 1): U64 => b\n"
    "actor Main\n"
    "  var _sink: Sink = One\n"
    "  new create(env: Env) => go(); warmup()\n"
    "  be warmup() => _sink = Two\n"
    "  be go() => let x = _sink.sink()";
  TEST_COMPILE(src);
  EXPECT_FALSE(has_copy("ref_sink_"));
  EXPECT_EQ((std::vector<size_t>{2}), roots_of_calls("sink", ".gc.dispatch"));
}

TEST_F(CodegenOptimisationTest, DefaultArgOfDispatchedBehaviorCollects)
{
  // The sender evaluates the default argument. The message's array is a root
  // while it does. The receiver isn't, because a collection during a behavior
  // releases no actors.
  const char* src =
    "primitive Helper\n"
    "  fun poll(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n"
    "trait tag Sink\n"
    "  be sink(a: Array[U64] iso, b: U64 = 0)\n"
    "actor One is Sink\n"
    "  be sink(a: Array[U64] iso, b: U64 = Helper.poll()) => None\n"
    "actor Two is Sink\n"
    "  be sink(a: Array[U64] iso, b: U64 = 1) => Array[U64]\n"
    "actor Main\n"
    "  var _sink: Sink = One\n"
    "  new create(env: Env) => go(); warmup()\n"
    "  be warmup() => _sink = Two\n"
    "  be go() => _sink.sink(recover Array[U64] end)";
  TEST_COMPILE(src);
  EXPECT_EQ((std::vector<size_t>{1}), roots_of_calls("sink", ".gc.dispatch"));
}

TEST_F(CodegenOptimisationTest, FunctionForABehaviorCollects)
{
  // One's sink is a function, so go runs it itself. go still needs held after
  // the call.
  const char* src =
    "trait tag Sink\n"
    "  be sink(a: Array[U64] iso)\n"
    "class One is Sink\n"
    "  new create() => None\n"
    "  fun tag sink(a: Array[U64] iso) =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "actor Two is Sink\n"
    "  new create() => None\n"
    "  be sink(a: Array[U64] iso) => None\n"
    "actor Main\n"
    "  var _last: (Array[U64] | None) = None\n"
    "  new create(env: Env) => go(3)\n"
    "  be go(n: U64) =>\n"
    "    let held = Array[U64]\n"
    "    let s: Sink = if n > 2 then One else Two end\n"
    "    s.sink(recover Array[U64] end)\n"
    "    _last = held";
  TEST_COMPILE(src);
  EXPECT_TRUE(has_copy("One$tag_sink_"));
  EXPECT_EQ((std::vector<std::vector<uint64_t>>{{PONY_TRACE_MUTABLE}}),
    frame_modes("Main$tag_go_", ""));
}

TEST_F(CodegenOptimisationTest, DispatchedCheapDefaultArgAddsNoRoots)
{
  // The methods collect, and their default arguments have nothing to collect.
  const char* src =
    "primitive Helper\n"
    "  fun poll(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n"
    "trait Sink\n"
    "  fun ref sink(a: Array[U64], b: U64 = 0): U64\n"
    "class One is Sink\n"
    "  fun ref sink(a: Array[U64], b: U64 = 1): U64 => Helper.poll() + b\n"
    "class Two is Sink\n"
    "  fun ref sink(a: Array[U64], b: U64 = 2): U64 => Helper.poll() + b\n"
    "actor Main\n"
    "  var _sink: Sink = One\n"
    "  new create(env: Env) => go(); warmup()\n"
    "  be warmup() => _sink = Two\n"
    "  be go() => let x = _sink.sink(Array[U64])";
  TEST_COMPILE(src);
  EXPECT_FALSE(has_copy("$$d1"));
  EXPECT_EQ((std::vector<size_t>{0, 0}),
    roots_of_calls("sink", ".gc.dispatch"));
}

TEST_F(CodegenOptimisationTest, DispatchTracesArgumentsAsItsTargetsDeclareThem)
{
  // One takes the array as a `val`, so the trace visits its content. Two takes
  // it as a `tag`, so the trace doesn't.
  const char* src =
    "primitive Helper\n"
    "  fun poll(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n"
    "trait Sink\n"
    "  fun ref sink(a: Array[U64] val, b: U64 = 0): U64\n"
    "class One is Sink\n"
    "  fun ref sink(a: Array[U64] val, b: U64 = Helper.poll()): U64 => b\n"
    "class Two is Sink\n"
    "  fun ref sink(a: Array[U64] tag, b: U64 = Helper.poll() + 1): U64 => b\n"
    "actor Main\n"
    "  var _sink: Sink = One\n"
    "  new create(env: Env) => go(); warmup()\n"
    "  be warmup() => _sink = Two\n"
    "  be go() => let x = _sink.sink(recover val Array[U64] end)";
  TEST_COMPILE(src);
  auto frames = frame_modes("sink", ".gc.dispatch");
  // The receiver is mutable in both.
  std::vector<std::vector<uint64_t>> expected = {
    {PONY_TRACE_MUTABLE, PONY_TRACE_IMMUTABLE},
    {PONY_TRACE_MUTABLE, PONY_TRACE_OPAQUE}};
  for(auto& modes : expected)
    std::sort(modes.begin(), modes.end());
  std::sort(expected.begin(), expected.end());
  EXPECT_EQ(expected, frames);
}

TEST_F(CodegenOptimisationTest, TagReceiverIsTracedAsATagInACallForABox)
{
  // Another actor can be changing the Owned. The union's other member makes the
  // call use the box version of f, which has the function of the tag version.
  // f collects while it still needs `this`.
  const char* src =
    "primitive Helper\n"
    "  fun poll(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n"
    "class Owned\n"
    "  var items: Array[U64] = Array[U64]\n"
    "  new create() => None\n"
    "  fun tag f(): U64 => Helper.poll() + g()\n"
    "  fun tag g(): U64 => 1\n"
    "class Shared\n"
    "  new create() => None\n"
    "  fun tag f(): U64 => 1\n"
    "actor Main\n"
    "  new create(env: Env) => go(Owned); go(recover val Shared end)\n"
    "  be go(x: (Owned tag | Shared val)) => x.f()";
  TEST_COMPILE(src);
  EXPECT_EQ((std::vector<std::vector<uint64_t>>{{PONY_TRACE_OPAQUE}}),
    frame_modes("Owned$tag_f_", ".gc"));
}

TEST_F(CodegenOptimisationTest, DispatchTracesATagReceiverAsATag)
{
  // Another actor can be changing the Owned. The union's other member makes the
  // call use the box version of f, and that member's f can read `this`.
  for(const char* members : {"(Owned tag | Shared val)",
    "(Shared val | Owned tag)"})
  {
    SCOPED_TRACE(members);
    std::string src = std::string(
      "primitive Helper\n"
      "  fun poll(): U64 =>\n"
      "    var i: U64 = 0\n"
      "    while i < 3 do\n"
      "      Array[U64]\n"
      "      i = i + 1\n"
      "    end\n"
      "    i\n"
      "class Owned\n"
      "  var items: Array[U64] = Array[U64]\n"
      "  new create() => None\n"
      "  fun tag f(a: U64 = Helper.poll()): U64 => a\n"
      "class Shared\n"
      "  new create() => None\n"
      "  fun box f(a: U64 = 1): U64 => a\n"
      "actor Main\n"
      "  new create(env: Env) => go(Owned); go(recover val Shared end)\n"
      "  be go(x: ") + members + ") => x.f()";
    TEST_COMPILE(src.c_str());
    EXPECT_EQ((std::vector<std::vector<uint64_t>>{{PONY_TRACE_OPAQUE}}),
      frame_modes("f", ".gc.dispatch"));
  }
}

TEST_F(CodegenOptimisationTest, RecursiveDispatchedDefaultArgChecksTheStack)
{
  // One's default argument calls Again.sink, which calls `sink` on a Sink
  // again. So the dispatch keeps a stack frame at each level. The body of One's
  // `sink` calls nothing that recurses.
  const char* src =
    "primitive Helper\n"
    "  fun poll(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n"
    "trait Sink\n"
    "  fun sink(a: Array[U64], b: U64 = 0): U64\n"
    "class One is Sink\n"
    "  new create() => None\n"
    "  fun sink(a: Array[U64], b: U64 = Again.sink()): U64 => b\n"
    "class Two is Sink\n"
    "  new create() => None\n"
    "  fun sink(a: Array[U64], b: U64 = 1): U64 => b\n"
    "primitive Again\n"
    "  fun sink(): U64 =>\n"
    "    let s: Sink = if Helper.poll() > 5 then One else Two end\n"
    "    s.sink(Array[U64])\n"
    "actor Main\n"
    "  new create(env: Env) => go()\n"
    "  be go() => let x = Again.sink()";
  TEST_COMPILE(src);
  auto dispatches = functions_named("sink", ".gc.dispatch");
  ASSERT_EQ(1u, dispatches.size());
  auto ordinary = ordinary_recursion_blocks(*dispatches[0]);
  size_t checks = 0;
  size_t polls = 0;
  size_t roots = 0;
  for(auto& block : *dispatches[0])
    for(auto& inst : block)
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if(call == nullptr || call->getCalledFunction() == nullptr)
        continue;
      auto name = call->getCalledFunction()->getName();
      checks += name == "ponyint_gc_has_stack";
      // Only a poll needs the actor, so no other path looks it up.
      if(name == "ponyint_gc_actor" || is_poll(inst))
        EXPECT_EQ(1u, ordinary.count(&block));
      polls += is_poll(inst);
      if(name.starts_with("gc_finish_roots") && ordinary.count(&block) != 0)
        roots += call->arg_size() - 1;
    }
  EXPECT_EQ(1u, checks);
  EXPECT_EQ(1u, polls);
  // The receiver and the array.
  EXPECT_EQ(2u, roots);
}

TEST_F(CodegenOptimisationTest, RecursiveDefaultArgIsNotMarkedAsAJump)
{
  if(!llvm::Triple(opt.triple).isArch64Bit())
    GTEST_SKIP() << NO_JUMP;
  opt.release = true;
  // Both Deep's step and the method that evaluates its default argument can
  // call walk again. Only the call to step ends the arm.
  const char* src =
    "trait Visitor\n"
    "  fun ref step(n: U64, a: U64 = 0): U64\n"
    "class Deep is Visitor\n"
    "  new create() => None\n"
    "  fun ref step(n: U64, a: U64 = Walker.walk(0, Deep)): U64 =>\n"
    "    if n == 0 then a else Walker.walk(n - 1, this) end\n"
    "class Flat is Visitor\n"
    "  new create() => None\n"
    "  fun ref step(n: U64, a: U64 = 1): U64 => a\n"
    "class Walker\n"
    "  fun ref walk(n: U64, v: Visitor): U64 =>\n"
    "    Array[U64]\n"
    "    if n == 0 then return 0 end\n"
    "    v.step(n)\n"
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    let v: Visitor = if n > 5 then Deep else Flat end\n"
    "    Walker.walk(n, v)";
  TEST_COMPILE(src);
  EXPECT_EQ((std::vector<std::string>{"Deep$ref_step_WWW_.gc"}),
    marked_jumps("step"));
}

TEST_F(CodegenOptimisationTest, DispatchToAMethodWithMoreParametersCollects)
{
  // The interface's method has fewer parameters than One's.
  const char* src =
    "primitive Helper\n"
    "  fun poll(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n"
    "interface Sink\n"
    "  fun ref sink(a: Array[U64]): U64\n"
    "class One\n"
    "  fun ref sink(a: Array[U64], b: U64 = Helper.poll()): U64 =>\n"
    "    Helper.poll() + b\n"
    "class Two\n"
    "  fun ref sink(a: Array[U64]): U64 => 2\n"
    "actor Main\n"
    "  var _sink: Sink = One\n"
    "  new create(env: Env) => go(); warmup()\n"
    "  be warmup() => _sink = Two\n"
    "  be go() => let x = _sink.sink(Array[U64])";
  TEST_COMPILE(src);
  EXPECT_EQ((std::vector<size_t>{2, 0}),
    roots_of_calls("sink", ".gc.dispatch"));
}

TEST_F(CodegenOptimisationTest, RecursionWithMoreParametersCollectsIfItCanJump)
{
  // The dispatch calls the collecting copy of More's step only if that call can
  // be a jump, because its caller relies on that. The eight parameters don't
  // fit in registers on any target. After a copy that returns nothing, the
  // dispatch would have to return `None`.
  struct
  {
    const char* params;
    const char* result;
    bool jumps;
  } const programs[] = {
    {"a: U64 = 1", "(String | None)", true},
    {"a: U64 = 1, b: U64 = 2, c: U64 = 3, d: U64 = 4, e: U64 = 5,\n"
      "    f: U64 = 6, g: U64 = 7", "(String | None)", false},
    {"a: U64 = 1", "None", false}};
  for(auto& program : programs)
  {
    SCOPED_TRACE(program.params);
    SCOPED_TRACE(program.result);
    std::string src = std::string("interface Step\n"
      "  fun step(n: U64): (String | None)\n"
      "class More\n"
      "  new create() => None\n"
      "  fun step(n: U64, ") + program.params + "): " + program.result +
      " =>\n"
      "    Array[U64]\n"
      "    if n > a then Steps(n).step(n - 1) end\n"
      "class Flat\n"
      "  new create() => None\n"
      "  fun step(n: U64): (String | None) => \"x\"\n"
      "primitive Steps\n"
      "  fun apply(n: U64): Step => if n > 2 then More else Flat end\n"
      "actor Main\n"
      "  new create(env: Env) => go(3)\n"
      "  be go(n: U64) => Steps(n).step(n)";
    TEST_COMPILE(src.c_str());
    bool jumps = program.jumps && llvm::Triple(opt.triple).isArch64Bit();
    EXPECT_EQ(jumps ? 1u : 0u, functions_named("More$ref_step_", ".gc").size());
  }
}

TEST_F(CodegenOptimisationTest, ArmWithMoreParametersKeepsTheOtherJumps)
{
  if(!llvm::Triple(opt.triple).isArch64Bit())
    GTEST_SKIP() << NO_JUMP;
  opt.release = true;
  // A call to a copy of More's step can't be a jump. If that step is recursive,
  // the dispatch calls the ordinary method. If it isn't, no level of the
  // recursion waits for it. A call that omits an argument makes no difference.
  struct
  {
    const char* body;
    const char* omitted;
    size_t copies;
  } const programs[] = {
    {"    Array[U64]\n"
      "    if n > a then Steps(n).step(n - 1) end\n", "", 0},
    {"    Array[U64]\n"
      "    if n > a then Steps(n).step(n - 1) end\n", ", a: U64 = 0", 0},
    {"    var i: U64 = 0\n"
      "    while i < 3 do\n"
      "      Array[U64]\n"
      "      i = i + 1\n"
      "    end\n"
      "    \"x\"\n", "", 1}};
  for(auto& program : programs)
  {
    SCOPED_TRACE(program.body);
    SCOPED_TRACE(program.omitted);
    std::string src = std::string("interface Step\n"
      "  fun step(n: U64") + program.omitted + "): (String | None)\n"
      "class Same\n"
      "  new create() => None\n"
      "  fun step(n: U64" + program.omitted + "): (String | None) =>\n"
      "    Array[U64]\n"
      "    if n > 1 then Steps(n).step(n - 1) end\n"
      "class More\n"
      "  new create() => None\n"
      "  fun step(n: U64, a: U64 = 1, b: U64 = 2, c: U64 = 3, d: U64 = 4,\n"
      "    e: U64 = 5, f: U64 = 6, g: U64 = 7): (String | None) =>\n" +
      program.body +
      "primitive Steps\n"
      "  fun apply(n: U64): Step => if n > 2 then Same else More end\n"
      "actor Main\n"
      "  new create(env: Env) => go(3)\n"
      "  be go(n: U64) => Steps(n).step(n)";
    TEST_COMPILE(src.c_str());
    EXPECT_EQ(program.copies, functions_named("More$ref_step_", ".gc").size());
    auto same = functions_named("Same$ref_step_", ".gc");
    ASSERT_EQ(1u, same.size());
    EXPECT_EQ(0u, stack_checks_in(same[0]));
    EXPECT_EQ((std::vector<std::string>{same[0]->getName().str()}),
      marked_jumps("step"));
  }
}

TEST_F(CodegenOptimisationTest, DispatchNeedsMethodsWithTheSameTypes)
{
  // A dispatch passes on its arguments and what the method returns. It can't
  // box them, or change whether the call is partial.
  struct
  {
    const char* called;
    const char* runs;
    const char* call;
    size_t dispatches;
  } const programs[] = {
    {"(a: U64): U64", "(a: U64, b: U64 = 1): U64", "w.work(1)", 1},
    {"(a: U64): U64", "(a: (U64 | None), b: U64 = 1): U64", "w.work(1)", 0},
    {"(a: U64): (U64 | None)", "(a: U64, b: U64 = 1): U64", "w.work(1)", 0},
    {"(a: U64): U64 ?", "(a: U64, b: U64 = 1): U64", "try w.work(1)? end",
      0}};
  for(auto& program : programs)
  {
    SCOPED_TRACE(program.called);
    SCOPED_TRACE(program.runs);
    std::string body = std::string("  new create() => None\n"
      "  fun work") + program.runs + " =>\n"
      "    var i: U64 = 0\n"
      "    while i < 3 do\n"
      "      Array[U64]\n"
      "      i = i + 1\n"
      "    end\n"
      "    i\n";
    std::string src = std::string("interface Work\n"
      "  fun work") + program.called + "\n"
      "class One\n" + body +
      "class Two\n" + body +
      "actor Main\n"
      "  new create(env: Env) => go(2)\n"
      "  be go(n: U64) =>\n"
      "    let w: Work = if n > 1 then One else Two end\n"
      "    " + program.call;
    TEST_COMPILE(src.c_str());
    EXPECT_EQ(program.dispatches,
      functions_named("work", ".gc.dispatch").size() +
      functions_named("work", ".gc.tail_dispatch").size());
  }
}

TEST_F(CodegenOptimisationTest, MemberWithMoreParametersKeepsTheOtherJumps)
{
  if(!llvm::Triple(opt.triple).isArch64Bit())
    GTEST_SKIP() << NO_JUMP;
  opt.release = true;
  // As in ArmWithMoreParametersKeepsTheOtherJumps, for a union. Neither step is
  // a subtype of the other.
  for(const char* members : {"(Same | More)", "(More | Same)"})
  {
    SCOPED_TRACE(members);
    std::string src = std::string("class Same\n"
      "  new create() => None\n"
      "  fun step(n: U64, s: String box): (String | None) =>\n"
      "    Array[U64]\n"
      "    if n > 1 then Steps(n).step(n - 1, \"x\") end\n"
      "class More\n"
      "  new create() => None\n"
      "  fun step(n: U64, s: String, a: U64 = 1, b: U64 = 2, c: U64 = 3,\n"
      "    d: U64 = 4, e: U64 = 5, f: U64 = 6): (String | None) =>\n"
      "    Array[U64]\n"
      "    if n > a then Steps(n).step(n - 1, \"x\") end\n"
      "primitive Steps\n"
      "  fun apply(n: U64): ") + members + " =>\n"
      "    if n > 2 then Same else More end\n"
      "actor Main\n"
      "  new create(env: Env) => go(3)\n"
      "  be go(n: U64) => Steps(n).step(n, \"x\")";
    TEST_COMPILE(src.c_str());
    EXPECT_EQ(0u, functions_named("More$ref_step_", ".gc").size());
    auto same = functions_named("Same$ref_step_", ".gc");
    ASSERT_EQ(1u, same.size());
    EXPECT_EQ(0u, stack_checks_in(same[0]));
    EXPECT_EQ((std::vector<std::string>{same[0]->getName().str()}),
      marked_jumps("step"));
  }
}

TEST_F(CodegenOptimisationTest, IntersectionWithMoreParametersCollects)
{
  if(!llvm::Triple(opt.triple).isArch64Bit())
    GTEST_SKIP() << NO_JUMP;
  opt.release = true;
  // Each class has all the parameters of Long's step, so none of the calls in
  // the recursion can be a jump.
  for(const char* members : {"(Short & Long)", "(Long & Short)"})
  {
    SCOPED_TRACE(members);
    std::string step = "fun step(n: U64, a: U64 = 1, b: U64 = 2, c: U64 = 3,\n"
      "    d: U64 = 4, e: U64 = 5, f: U64 = 6, g: U64 = 7): (String | None)";
    std::string body = " =>\n"
      "    Array[U64]\n"
      "    if n > a then Steps(n).step(n - 1) end\n";
    std::string src = "interface Short\n"
      "  fun step(n: U64): (String | None)\n"
      "interface Long\n"
      "  " + step + "\n"
      "class One\n"
      "  new create() => None\n"
      "  " + step + body +
      "class Two\n"
      "  new create() => None\n"
      "  " + step + body +
      "primitive Steps\n"
      "  fun apply(n: U64): " + members + " =>\n"
      "    if n > 2 then One else Two end\n"
      "actor Main\n"
      "  new create(env: Env) => go(3)\n"
      "  be go(n: U64) => Steps(n).step(n)";
    TEST_COMPILE(src.c_str());
    auto one = functions_named("One$ref_step_", ".gc");
    ASSERT_EQ(1u, one.size());
    EXPECT_LE(1u, stack_checks_in(one[0]));
  }
}

TEST_F(CodegenOptimisationTest, DispatchDoesNotPollWithAResultItCannotTrace)
{
  if(!llvm::Triple(opt.triple).isArch64Bit())
    GTEST_SKIP() << NO_JUMP;
  opt.release = true;
  // Flat's step doesn't poll, and the dispatch can't trace what it returns.
  const char* src =
    "trait Visitor\n"
    "  fun ref step(n: U64, p: Pointer[None]): Pointer[None]\n"
    "class Deep is Visitor\n"
    "  new create() => None\n"
    "  fun ref step(n: U64, p: Pointer[None]): Pointer[None] =>\n"
    "    if n == 0 then p else Walker.walk(n - 1, this, p) end\n"
    "class Flat is Visitor\n"
    "  new create() => None\n"
    "  fun ref step(n: U64, p: Pointer[None]): Pointer[None] => p\n"
    "class Walker\n"
    "  fun ref walk(n: U64, v: Visitor, p: Pointer[None]): Pointer[None] =>\n"
    "    Array[U64]\n"
    "    v.step(n, p)\n"
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    let v: Visitor = if n > 5 then Deep else Flat end\n"
    "    Walker.walk(n, v, Pointer[None])";
  TEST_COMPILE(src);
  auto dispatches = functions_named("step", ".gc.tail_dispatch");
  ASSERT_EQ(1u, dispatches.size());
  EXPECT_EQ(0u, polls_in("step", ".gc.tail_dispatch"));
  for(auto& inst : llvm::instructions(*dispatches[0]))
    if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
      EXPECT_NE("ponyint_gc_actor", call->getCalledOperand()->getName());
}

TEST_F(CodegenOptimisationTest, DefaultArgNextToAnUntraceableArgIsOrdinary)
{
  // The dispatch can't trace the pointer, and the target still needs it after
  // the recursive default argument.
  const char* src =
    "trait Sink\n"
    "  fun sink(a: Pointer[None], b: U64 = 0): U64\n"
    "class One is Sink\n"
    "  new create() => None\n"
    "  fun sink(a: Pointer[None], b: U64 = Again.sink()): U64 => b\n"
    "class Two is Sink\n"
    "  new create() => None\n"
    "  fun sink(a: Pointer[None], b: U64 = 1): U64 => b\n"
    "primitive Again\n"
    "  fun sink(n: U64 = 3): U64 =>\n"
    "    Array[U64]\n"
    "    let s: Sink = if n > 5 then One else Two end\n"
    "    s.sink(Pointer[None])\n"
    "actor Main\n"
    "  new create(env: Env) => go()\n"
    "  be go() => let x = Again.sink()";
  TEST_COMPILE(src);
  auto dispatches = functions_named("sink", ".gc.dispatch");
  ASSERT_EQ(1u, dispatches.size());
  for(auto& inst : llvm::instructions(*dispatches[0]))
    if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
      if(call->getCalledFunction() != nullptr)
      {
        auto name = call->getCalledFunction()->getName();
        EXPECT_FALSE(name.ends_with(".gc") || name.starts_with("ponyint_gc_"))
          << name.str();
      }
}

TEST_F(CodegenOptimisationTest, TailDispatchPollsAfterACheapMethodWithADefault)
{
  if(!llvm::Triple(opt.triple).isArch64Bit())
    GTEST_SKIP() << NO_JUMP;
  opt.release = true;
  // walk doesn't poll after the last call, because it can run Deep's step.
  // Flat's step doesn't poll, so the dispatch does after it, although Flat's
  // default argument can collect.
  const char* src =
    "primitive Helper\n"
    "  fun poll(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n"
    "trait Visitor\n"
    "  fun ref step(n: U64, a: U64 = 0): U64\n"
    "class Deep is Visitor\n"
    "  fun ref step(n: U64, a: U64 = 1): U64 =>\n"
    "    if n == 0 then a else Walker.walk(n - 1, this) end\n"
    "class Flat is Visitor\n"
    "  fun ref step(n: U64, a: U64 = Helper.poll()): U64 => a\n"
    "class Walker\n"
    "  fun ref walk(n: U64, v: Visitor): U64 =>\n"
    "    Array[U64]\n"
    "    v.step(n)\n"
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    let v: Visitor = if n > 5 then Deep else Flat end\n"
    "    Walker.walk(n, v)";
  TEST_COMPILE(src);
  EXPECT_EQ(1u, polls_in("step", ".gc.tail_dispatch"));
}

TEST_F(CodegenOptimisationTest, DispatchCallsCheapMethodWithDefaultDirectly)
{
  // Each method has more parameters than the interface's. Only One collects.
  // RemoveIdlePolls can't remove polls if the dispatch uses the vtable.
  const char* src =
    "primitive Helper\n"
    "  fun poll(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n"
    "interface Sink\n"
    "  fun ref sink(a: U64): U64\n"
    "class One\n"
    "  fun ref sink(a: U64, b: U64 = 1): U64 => Helper.poll() + b\n"
    "class Two\n"
    "  fun ref sink(a: U64, b: U64 = 2): U64 => a + b\n"
    "actor Main\n"
    "  var _sink: Sink = One\n"
    "  new create(env: Env) => go(); warmup()\n"
    "  be warmup() => _sink = Two\n"
    "  be go() => let x = _sink.sink(3)";
  TEST_COMPILE(src);
  auto dispatches = functions_named("sink", ".gc.dispatch");
  ASSERT_EQ(1u, dispatches.size());
  std::set<std::string> called;
  for(auto& inst : llvm::instructions(*dispatches[0]))
  {
    auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
    if(call == nullptr)
      continue;
    ASSERT_NE(nullptr, call->getCalledFunction());
    called.insert(call->getCalledFunction()->getName().str());
  }
  EXPECT_EQ((std::set<std::string>{"One$ref_sink$$d1_W", "One$ref_sink_WWW_.gc",
    "Two$ref_sink$$d1_W", "Two$ref_sink_WWW"}), called);
}

TEST_F(CodegenOptimisationTest, FunctionThatOnlySendsCanCollect)
{
  // The behavior has a parameter that the interface's doesn't have, so nothing
  // in `send` shows that the call evaluates a default argument.
  const char* src =
    "primitive Helper\n"
    "  fun poll(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n"
    "interface tag Sink\n"
    "  be sink(a: U64)\n"
    "actor One\n"
    "  be sink(a: U64, b: U64 = Helper.poll()) => None\n"
    "actor Two\n"
    "  be sink(a: U64) => Array[U64]\n"
    "primitive Sends\n"
    "  fun send(to: Sink) => to.sink(1)\n"
    "actor Main\n"
    "  new create(env: Env) => go(3)\n"
    "  be go(n: U64) => Sends.send(if n > 2 then One else Two end)";
  TEST_COMPILE(src);
  EXPECT_TRUE(has_copy("Sends$val_send_"));
}

TEST_F(CodegenOptimisationTest, ValuePatternEqCollects)
{
  // The next case reads the operand, so it is a root while `eq` runs.
  const char* src =
    "primitive Helper\n"
    "  fun poll(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n"
    "class Equals\n"
    "  let _n: U64\n"
    "  new create(n: U64) => _n = n\n"
    "  fun eq(that: Array[U64]): Bool => Helper.poll() == _n\n"
    "actor Main\n"
    "  var _last: (Array[U64] | None) = None\n"
    "  new create(env: Env) => go()\n"
    "  be go() =>\n"
    "    match make()\n"
    "    | Equals(4) => None\n"
    "    | let a: Array[U64] => _last = a\n"
    "    end\n"
    "  fun make(): Array[U64] => Array[U64]";
  TEST_COMPILE(src);
  ASSERT_TRUE(has_copy("_eq_"));
  EXPECT_EQ((std::vector<size_t>{1}), roots_of_calls("Main$tag_go_"));
}

TEST_F(CodegenOptimisationTest, PatternWithoutGarbageHasNoCollectingCopy)
{
  // Comparing with a number or a primitive reaches nothing that can collect.
  for(const char* patterns : {"    | 1 => 10\n    | 2 => 20\n",
    "    | Red => 10\n    | Blue => 20\n"})
  {
    SCOPED_TRACE(patterns);
    std::string src = std::string("primitive Red\n"
      "primitive Blue\n"
      "primitive Name\n"
      "  fun find(n: (U64 | Red | Blue)): U64 =>\n"
      "    match n\n") + patterns +
      "    else 30 end\n"
      "actor Main\n"
      "  new create(env: Env) => go(3)\n"
      "  be go(n: U64) =>\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      Array[U64]\n"
      "      i = i + Name.find(i) + Name.find(Red) + Name.find(Blue)\n"
      "    end";
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(functions_named("Name$val_find_", "").empty());
    EXPECT_FALSE(has_copy("Name$val_find_"));
  }
}

TEST_F(CodegenOptimisationTest, ValuePatternCallsAMethodThatCanCollect)
{
  // Nothing else in find can collect. The pattern is a parameter, so evaluating
  // it makes no call.
  const char* src =
    "primitive Helper\n"
    "  fun poll(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n"
    "class Equals\n"
    "  fun eq(that: U64): Bool => Helper.poll() == that\n"
    "primitive Find\n"
    "  fun find(n: U64, e: Equals box): U64 =>\n"
    "    match n\n"
    "    | e => 1\n"
    "    else 2 end\n"
    "actor Main\n"
    "  new create(env: Env) => go(3)\n"
    "  be go(n: U64) => let x = Find.find(n, Equals)";
  TEST_COMPILE(src);
  EXPECT_TRUE(has_copy("Find$val_find_"));
}

TEST_F(CodegenOptimisationTest, OmittedDefaultArgRootsTheOthers)
{
  // Omitted default arguments run after the receiver and any provided
  // arguments.
  const char* src =
    "primitive Helper\n"
    "  fun poll(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n"
    "actor Main\n"
    "  var _last: (Array[U64] | None) = None\n"
    "  new create(env: Env) => go(); warmup()\n"
    "  be warmup() => Helper.poll()\n"
    "  be go() => sink(where b = make())\n"
    "  fun ref sink(a: U64 = Helper.poll(), b: Array[U64] = Array[U64]) =>\n"
    "    _last = b\n"
    "  fun make(): Array[U64] => Array[U64]";
  TEST_COMPILE(src);
  ASSERT_TRUE(has_copy("_poll_"));
  EXPECT_EQ((std::vector<size_t>{1}), roots_of_calls("Main$tag_go_"));
}

TEST_F(CodegenOptimisationTest,
  ZeroArgOmittedDefaultRootsTheReceiver)
{
  // With no provided arguments, the receiver runs before omitted defaults and
  // leaves a live temporary.
  const char* src =
    "primitive Helper\n"
    "  fun poll(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n"
    "class Sink\n"
    "  var _x: U64 = 0\n"
    "  fun ref sink(a: U64 = Helper.poll()) => _x = a\n"
    "actor Main\n"
    "  new create(env: Env) => go(); warmup()\n"
    "  be warmup() => Helper.poll()\n"
    "  be go() => make_sink().sink()\n"
    "  fun make_sink(): Sink => Sink";
  TEST_COMPILE(src);
  ASSERT_TRUE(has_copy("_poll_"));
  EXPECT_EQ((std::vector<size_t>{1}), roots_of_calls("Main$tag_go_"));
}

TEST_F(CodegenOptimisationTest, WhereArgAfterOmittedLocDefaultCollects)
{
  // Skipping an earlier `= __loc` default keeps TK_ARGORDER, so the provided
  // `where` argument is still the first evaluated argument.
  const char* src =
    "interface val SourceLoc\n"
    "  fun tag line(): USize\n"
    "actor Main\n"
    "  var _last: U64 = 0\n"
    "  new create(env: Env) => go()\n"
    "  be go() => with_loc(where b = poll())\n"
    "  fun ref with_loc(loc: SourceLoc = __loc, b: U64 = 0) =>\n"
    "    let _ = loc\n"
    "    _last = b\n"
    "  fun poll(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i";
  TEST_COMPILE(src);
  ASSERT_TRUE(has_copy("_poll_"));
  bool behavior_calls_a_copy = false;
  for(auto* fn : functions_named("Main$tag_go_", ""))
    for(auto& block : *fn)
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(call->getCalledFunction() != nullptr &&
            call->getCalledFunction()->getName().ends_with(".gc"))
            behavior_calls_a_copy = true;
  EXPECT_TRUE(behavior_calls_a_copy);
}

TEST_F(CodegenOptimisationTest, InfixBinopRhsRootsTheReceiver)
{
  const char* src =
    "class Num\n"
    "  var _v: U64\n"
    "  new create(v: U64) => _v = v\n"
    "  fun add(x: U64): U64 => _v + x\n"
    "actor Main\n"
    "  var _last: U64 = 0\n"
    "  new create(env: Env) => go(); warmup()\n"
    "  be warmup() => poll()\n"
    "  be go() => _last = make_num() + poll()\n"
    "  fun make_num(): Num => Num(1)\n"
    "  fun poll(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i";
  TEST_COMPILE(src);
  ASSERT_TRUE(has_copy("_poll_"));
  EXPECT_EQ((std::vector<size_t>{1}), roots_of_calls("Main$tag_go_"));
}

TEST_F(CodegenOptimisationTest, InfixInlinedBinopRhsCollects)
{
  const char* src =
    "actor Main\n"
    "  var _last: U64 = 0\n"
    "  new create(env: Env) => go(); warmup()\n"
    "  be warmup() => poll()\n"
    "  be go() => _last = left_val() + poll()\n"
    "  fun left_val(): U64 => 1\n"
    "  fun poll(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i";
  TEST_COMPILE(src);
  ASSERT_TRUE(has_copy("_poll_"));
  EXPECT_EQ((std::vector<size_t>{0}), roots_of_calls("Main$tag_go_"));
}

TEST_F(CodegenOptimisationTest, ExplicitInlinedOperatorCallArgCollects)
{
  // Explicit left_val().add(poll()) evaluates poll() before left_val().
  const char* src =
    "actor Main\n"
    "  var _last: U64 = 0\n"
    "  new create(env: Env) => go()\n"
    "  be go() => _last = left_val().add(poll())\n"
    "  fun left_val(): U64 => 1\n"
    "  fun poll(): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i";
  TEST_COMPILE(src);
  ASSERT_TRUE(has_copy("_poll_"));
  bool behavior_calls_a_copy = false;
  for(auto* fn : functions_named("Main$tag_go_", ""))
    for(auto& block : *fn)
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(call->getCalledFunction() != nullptr &&
            call->getCalledFunction()->getName().ends_with(".gc"))
            behavior_calls_a_copy = true;
  EXPECT_TRUE(behavior_calls_a_copy);
}

TEST_F(CodegenOptimisationTest, ShortCircuitBoolRhsCollects)
{
  const char* src =
    "actor Main\n"
    "  var _last: Bool = false\n"
    "  new create(env: Env) => go(true); go_const(); warmup()\n"
    "  be warmup() => poll()\n"
    "  be go(flag: Bool) => _last = flag and poll()\n"
    "  be go_const() => _last = true and poll()\n"
    "  fun poll(): Bool =>\n"
    "    var i: U64 = 0\n"
    "    while i < 3 do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i > 0";
  TEST_COMPILE(src);
  ASSERT_TRUE(has_copy("_poll_"));
  EXPECT_EQ((std::vector<size_t>{0, 0}), roots_of_calls("Main$tag_go"));
}

TEST_F(CodegenOptimisationTest, InfixAliasedTrnFieldIftypeSpecializationReachesBox)
{
  const char* src =
    "class Foo\n"
    "  var v: U64 = 1\n"
    "class Cell[T]\n"
    "  let x: T\n"
    "  new create(x': T) => x = consume x'\n"
    "class Holder[A]\n"
    "  fun box add(a: A): (U64 | String) => \"default\"\n"
    "  fun box add(a: A): U64 iftype A <: Cell[this->Foo ref] ref => 42\n"
    "actor Main\n"
    "  var h: Holder[Cell[Foo box] ref] trn\n"
    "  var last: (U64 | String) = 0\n"
    "  new create(env: Env) =>\n"
    "    h = recover Holder[Cell[Foo box] ref] end\n"
    "    let c: Cell[Foo box] ref = Cell[Foo box](Foo)\n"
    "    last = h + c\n";

  TEST_COMPILE(src);
  bool calls_box_add = false;
  bool calls_ref_add = false;
  for(auto* fn : functions_named("Main$tag_create_", ""))
    for(auto& block : *fn)
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(auto* callee = call->getCalledFunction())
          {
            auto name = callee->getName();
            if(name.contains("Holder_") && name.contains("$box_add_"))
              calls_box_add = true;
            if(name.contains("Holder_") && name.contains("$ref_add_"))
              calls_ref_add = true;
          }
  EXPECT_TRUE(calls_box_add);
  EXPECT_FALSE(calls_ref_add);
}

TEST_F(CodegenOptimisationTest, IntersectionConstraintShortCircuits)
{
  const char* src =
    "interface val _HasWideAnd\n"
    "  fun box op_and(y: Bool): Any val\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run[Bool](true)\n"
    "  fun run[X: (_HasWideAnd & Bool)](x: X): Any val =>\n"
    "    x and x\n";

  TEST_COMPILE(src);
  auto runs = functions_named("Main$box_run_", "");
  ASSERT_FALSE(runs.empty());
  for(auto* fn : runs)
  {
    bool short_circuits = false;
    for(auto& block : *fn)
      if(block.getName().starts_with("sc_right"))
        short_circuits = true;
    EXPECT_TRUE(short_circuits);
  }
}

TEST_F(CodegenOptimisationTest, MarksOnlyDispatchFunctionsAndHandlers)
{
  // Neither a behavior's send wrapper nor a collecting copy gets the mark.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => Worker.go(3)\n"
    "actor Worker\n"
    "  var _last: Array[U64] = Array[U64]\n"
    "  be go(n: U64) => _last = make(n)\n"
    "  fun ref make(n: U64): Array[U64] =>\n"
    "    var a = Array[U64]\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      a = Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    a";
  TEST_COMPILE(src);
  ASSERT_TRUE(has_copy("Worker$ref_make_"));
  std::set<std::string> handlers;
  for(const char* name :
    {"Main$tag_create_", "Worker$tag_create_", "Worker$tag_go_"})
    for(auto* fn : functions_named(name, ""))
      if(!fn->getName().ends_with("__send"))
        handlers.insert(fn->getName().str());
  EXPECT_EQ(3u, handlers.size());
  handlers.insert("Main$Dispatch");
  handlers.insert("Worker$Dispatch");
  std::set<std::string> marked;
  for(auto& fn : *llvm::unwrap(compile->module))
    if(fn.hasFnAttribute(PONY_ATTR_NEVER_RECURSES))
      marked.insert(fn.getName().str());
  EXPECT_EQ(handlers, marked);
}

TEST_F(CodegenOptimisationTest, CallsAMarkedFunctionOnlyFromItsDispatch)
{
  // The argument in the comment above genfun_mark_never_recurses holds only
  // while these are the only callers: only a Dispatch function calls a handler,
  // and only a type descriptor refers to a Dispatch function. The program sends
  // behaviors to `this`, through an interface and to an actor of a generic
  // type.
  const char* src =
    "interface tag Pinger\n"
    "  be ping(n: U64)\n"
    "actor Gen[A: Any val]\n"
    "  var _last: (A | None) = None\n"
    "  be put(a: A) => _last = a\n"
    "actor Main is Pinger\n"
    "  new create(env: Env) =>\n"
    "    ping(3)\n"
    "    let p: Pinger = this\n"
    "    p.ping(2)\n"
    "    Gen[U64].put(1)\n"
    "  be ping(n: U64) => if n > 0 then ping(n - 1) end";
  TEST_COMPILE(src);
  size_t dispatches = 0;
  size_t handlers = 0;
  for(auto& fn : *llvm::unwrap(compile->module))
  {
    if(!fn.hasFnAttribute(PONY_ATTR_NEVER_RECURSES))
      continue;
    SCOPED_TRACE(fn.getName().str());
    bool dispatch = fn.getName().ends_with("$Dispatch");
    (dispatch ? dispatches : handlers)++;
    for(llvm::User* user : fn.users())
    {
      if(dispatch)
      {
        EXPECT_TRUE(llvm::isa<llvm::Constant>(user));
        continue;
      }
      auto* call = llvm::dyn_cast<llvm::CallBase>(user);
      ASSERT_NE(nullptr, call);
      EXPECT_EQ(&fn, call->getCalledFunction());
      EXPECT_TRUE(call->getFunction()->getName().ends_with("$Dispatch"));
    }
  }
  EXPECT_EQ(2u, dispatches);
  // Main.create, Main.ping, Gen[U64].create and Gen[U64].put.
  EXPECT_EQ(4u, handlers);
}

TEST_F(CodegenOptimisationTest, UnionResultFixtureCopyNeverPolls)
{
  // Codegen for _UnionWalker.never_polls in
  // test/midbehavior-gc/_union_result.pony emits a collecting copy that never
  // polls and doesn't use its parent parameter. never_polls here has the same
  // shape as never_polls there, using U64 for USize and a constant for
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
    "    let p = Pointer[None]\n"
    "    while i > 0 do\n"
    "      t = t + 3\n"
    "      i = i - 1\n"
    "    end\n"
    "    if (t == 0) and p.is_null() then None else t end";
  TEST_COMPILE(src);
  auto copies = functions_named("_UnionWalker$ref_never_polls_", ".gc");
  ASSERT_EQ(1u, copies.size());
  EXPECT_EQ(0u, polls_in("_UnionWalker$ref_never_polls_", ".gc"));
  EXPECT_TRUE(copies[0]->getArg(copies[0]->arg_size() - 1)->use_empty());
  size_t from_behavior = 0;
  for(auto* user : copies[0]->users())
    if(auto* call = llvm::dyn_cast<llvm::CallInst>(user))
      if(call->getFunction()->getName().starts_with("Main$tag_run"))
        from_behavior++;
  EXPECT_EQ(1u, from_behavior);
}

static bool ordinary_reaches_allocation(llvm::Module& m,
  llvm::StringRef prefix, llvm::StringRef contains)
{
  llvm::SmallPtrSet<llvm::Function*, 8> seen;
  llvm::SmallVector<llvm::Function*, 8> work;
  for(auto& fn : m)
  {
    if(fn.getName().starts_with(prefix) && fn.getName().contains(contains) &&
      !fn.getName().ends_with(".gc"))
      work.push_back(&fn);
  }
  while(!work.empty())
  {
    llvm::Function* fn = work.pop_back_val();
    if(!seen.insert(fn).second)
      continue;
    for(auto& block : *fn)
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(auto* callee = llvm::dyn_cast<llvm::Function>(
            call->getCalledOperand()))
          {
            if(pony::isAllocationFunction(callee))
              return true;
            if(!callee->isDeclaration())
              work.push_back(callee);
          }
  }
  return false;
}

TEST_F(CodegenOptimisationTest,
  CallRewriteRedirectsNonAllocatingOrNonCollectingCopies)
{
  // The else keeps sum's ordinary method from calling None's constructor, which
  // isn't defined in this test's module.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    Walker.sum(n)\n"
    "    Walker.never_polls(n, 1)\n"
    "    Walker.boxed(n)\n"
    "class Walker\n"
    "  fun less(i: U64): U64 => i - 1\n"
    "  fun \\noinline\\ sum(n: U64): U64 =>\n"
    "    var i = n\n"
    "    var t: U64 = 0\n"
    "    while i > 0 do\n"
    "      t = t + 3\n"
    "      i = less(i)\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "    t\n"
    "  fun \\noinline\\ never_polls(n: U64, k: U64): (U64 | None) =>\n"
    "    var i = n\n"
    "    var t = k\n"
    "    let p = Pointer[None]\n"
    "    while i > 0 do\n"
    "      t = t + 3\n"
    "      i = i - 1\n"
    "    end\n"
    "    if (t == 0) and p.is_null() then None else t end\n"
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
      if(fn.getName().starts_with("Main$tag_run"))
        for(auto& block : fn)
          for(auto& inst : block)
            if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
              if(auto* callee = call->getCalledFunction())
                if(callee->getName().starts_with("Walker$"))
                  names.push_back(callee->getName().str());
    return names;
  };
  bool sum_copy_before = false;
  bool never_polls_copy_before = false;
  bool boxed_copy_before = false;
  for(auto& name : called_from_behavior())
  {
    bool copy = llvm::StringRef(name).ends_with(".gc");
    if(name.find("_sum_") != std::string::npos)
      sum_copy_before |= copy;
    if(name.find("_never_polls_") != std::string::npos)
      never_polls_copy_before |= copy;
    if(name.find("_boxed_") != std::string::npos)
      boxed_copy_before |= copy;
  }
  ASSERT_TRUE(sum_copy_before);
  ASSERT_TRUE(never_polls_copy_before);
  ASSERT_TRUE(boxed_copy_before);
  EXPECT_GT(polls_in("Walker$ref_sum_", ".gc"), 0u);
  EXPECT_EQ(0u, polls_in("Walker$ref_never_polls_", ".gc"));
  EXPECT_GT(polls_in("Walker$ref_boxed_", ".gc"), 0u);
  ASSERT_TRUE(ordinary_reaches_allocation(*module, "Walker$ref_never_polls_",
    ""));
  llvm::ModuleAnalysisManager analyses;
  pony::OptimizeGcCalls(true).run(*module, analyses);
  pony::OptimizeGcCalls().run(*module, analyses);
  bool sum_ordinary = false;
  bool never_polls_ordinary = false;
  bool boxed_copy = false;
  for(auto& name : called_from_behavior())
  {
    bool copy = llvm::StringRef(name).ends_with(".gc");
    if(name.find("_sum_") != std::string::npos)
    {
      EXPECT_FALSE(copy) << name;
      sum_ordinary |= !copy;
    }
    if(name.find("_never_polls_") != std::string::npos)
    {
      EXPECT_FALSE(copy) << name;
      never_polls_ordinary |= !copy;
    }
    if(name.find("_boxed_") != std::string::npos)
    {
      EXPECT_TRUE(copy) << name;
      boxed_copy |= copy;
    }
  }
  EXPECT_TRUE(sum_ordinary);
  EXPECT_TRUE(never_polls_ordinary);
  EXPECT_TRUE(boxed_copy);
}

TEST_F(CodegenOptimisationTest, RedirectNonCollectingCopyDropsFrameSetup)
{
  const char* src =
    "class val _Root\n"
    "  let v: U64\n"
    "  new val create(v': U64) => v = v'\n"
    "primitive Walker\n"
    "  fun \\noinline\\ never_polls(n: U64, k: U64): (U64 | None) =>\n"
    "    var i = n\n"
    "    var t = k\n"
    "    let p = Pointer[None]\n"
    "    while i > 0 do\n"
    "      t = t + 3\n"
    "      i = i - 1\n"
    "    end\n"
    "    if (t == 0) and p.is_null() then None else t end\n"
    "actor Main\n"
    "  var _out: U64 = 0\n"
    "  new create(env: Env) => run(_Root(3), 3)\n"
    "  be run(keep: _Root val, n: U64) =>\n"
    "    let r = Walker.never_polls(n, 1)\n"
    "    match r\n"
    "    | let u: U64 => _out = u + keep.v\n"
    "    else _out = keep.v\n"
    "    end";
  auto count_records = [](llvm::Function& fn)
  {
    size_t n = 0;
    for(auto& block : fn)
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(pony::isGcRecord(*call))
            n++;
    return n;
  };
  auto prepare = [&](llvm::Module& m)
  {
    bool saw_tracer = false;
    for(auto& fn : m)
    {
      if(fn.getName().contains("gc_trace_frame"))
      {
        fn.setLinkage(llvm::GlobalValue::PrivateLinkage);
        saw_tracer = true;
      }
    }
    EXPECT_TRUE(saw_tracer);
    llvm::Function* run = nullptr;
    llvm::Function* copy = nullptr;
    for(auto& fn : m)
    {
      if(fn.getName().starts_with("Main$tag_run") &&
        !fn.getName().ends_with("__send"))
        run = &fn;
      if(fn.getName().starts_with("Walker$") &&
        fn.getName().contains("_never_polls_") &&
        fn.getName().ends_with(".gc"))
        copy = &fn;
    }
    ASSERT_NE(nullptr, run);
    ASSERT_NE(nullptr, copy);
    EXPECT_TRUE(ordinary_reaches_allocation(m, "Walker$", "_never_polls_"));
    size_t copy_polls = 0;
    for(auto& block : *copy)
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(pony::isGcPoll(call->getCalledFunction()))
            copy_polls++;
    EXPECT_EQ(0u, copy_polls);
    llvm::CallBase* call_copy = nullptr;
    for(auto& block : *run)
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(call->getCalledFunction() == copy)
            call_copy = call;
    ASSERT_NE(nullptr, call_copy);
    ASSERT_GT(call_copy->arg_size(), 0u);
    // Only targets that support native frame maps wrap the frame pointer.
    auto* frame = call_copy->getArgOperand(call_copy->arg_size() - 1);
    if(target_is_linux(opt.triple) && target_is_x86(opt.triple) &&
      !target_is_ilp32(opt.triple))
    {
      auto* record = llvm::dyn_cast<llvm::CallBase>(frame);
      ASSERT_NE(nullptr, record);
      ASSERT_TRUE(pony::isGcRecord(*record));
      frame = record->getArgOperand(0);
    }
    EXPECT_TRUE(llvm::isa<llvm::AllocaInst>(frame));
  };
  DO(post_link(src, [&](llvm::Module& m, Lto)
  {
    llvm::Function* run = nullptr;
    size_t tracers = 0;
    for(auto& fn : m)
    {
      if(fn.getName().starts_with("Main$tag_run") &&
        !fn.getName().ends_with("__send"))
        run = &fn;
      if(fn.getName().contains("gc_trace_frame"))
        tracers++;
    }
    ASSERT_NE(nullptr, run);
    EXPECT_TRUE(ordinary_reaches_allocation(m, "Walker$", "_never_polls_"));
    EXPECT_EQ(0u, tracers);
    EXPECT_EQ(0u, count_records(*run));
    size_t allocas = 0;
    bool calls_ordinary = false;
    for(auto& block : *run)
    {
      for(auto& inst : block)
      {
        allocas += llvm::isa<llvm::AllocaInst>(&inst);
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
        {
          if(auto* callee = llvm::dyn_cast<llvm::Function>(
            call->getCalledOperand()))
          {
            EXPECT_FALSE(callee->getName().ends_with(".gc"))
              << callee->getName().str();
            if(callee->getName().starts_with("Walker$") &&
              callee->getName().contains("_never_polls_"))
              calls_ordinary = true;
          }
        }
      }
    }
    EXPECT_EQ(0u, allocas);
    EXPECT_TRUE(calls_ordinary);
  }, RootCopies::made, Modules::all, prepare));
}

TEST_F(CodegenOptimisationTest, ThinLtoSplitEmitsRedirectedCrossPackageGcCall)
{
  const char* summer =
    "primitive Summer\n"
    "  fun \\noinline\\ fib(n: U64): U64 =>\n"
    "    if n < 2 then n else fib(n - 1) + fib(n - 2) end\n";
  const char* src =
    "use \"summer\"\n"
    "class _Box\n"
    "  var x: U64 = 0\n"
    "actor Main\n"
    "  var saved: (_Box | None) = None\n"
    "  var out: U64 = 0\n"
    "  new create(env: Env) => run(5)\n"
    "  be run(n: U64) =>\n"
    "    let keep: _Box = _Box\n"
    "    out = Summer.fib(n)\n"
    "    saved = keep\n";

  add_module("summer", summer);

  struct CleanupGuard
  {
    std::string dir;
    const char** files = nullptr;
    size_t count = 0;

    ~CleanupGuard()
    {
      if(files != nullptr)
        cleanup_bc_files(files, count);
      if(!dir.empty())
      {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        EXPECT_FALSE(ec) << ec.message();
      }
    }
  } guard{make_test_dir(testing::TempDir() + "ponyc_thinlto_gc_split")};

  opt.release = true;
  opt.fat_lto = false;
  opt.output = guard.dir.c_str();
  TEST_COMPILE(src);
  ASSERT_TRUE(pony_specific_opt(compile));
  ASSERT_GT(compile->per_module_count, 1u);

  bool saw_pre_gc_call = false;
  bool saw_pre_trace_store = false;
  bool saw_pre_gc_record = false;
  bool saw_pre_gc_frame = false;
  for(size_t i = 0; i < compile->per_module_count; i++)
  {
    llvm::Module& pre = *llvm::unwrap(compile->per_module_states[i].module);
    for(auto& fn : pre)
    {
      if(!fn.isDeclaration() && fn.getName().starts_with("Main$tag_run") &&
        !fn.getName().ends_with("__send"))
      {
        for(auto& bb : fn)
        {
          for(auto& inst : bb)
          {
            if(auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst))
              if(auto* val_fn =
                llvm::dyn_cast<llvm::Function>(store->getValueOperand()))
                if(val_fn->getName().starts_with("gc_trace_frame"))
                  saw_pre_trace_store = true;
            if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
            {
              if(pony::isGcRecord(*call))
                saw_pre_gc_record = true;
              if(call->getMetadata(PONY_MD_GC_FRAME) != nullptr)
                saw_pre_gc_frame = true;
              if(auto* callee = call->getCalledFunction())
                if(callee->getName().starts_with("summer$Summer$val_fib_") &&
                  callee->getName().ends_with(".gc"))
                  saw_pre_gc_call = true;
            }
          }
        }
      }
    }
  }
  EXPECT_TRUE(saw_pre_gc_call);
  EXPECT_TRUE(saw_pre_trace_store);
  if(target_is_linux(opt.triple) && target_is_x86(opt.triple) &&
    !target_is_ilp32(opt.triple))
  {
    EXPECT_TRUE(saw_pre_gc_record);
    EXPECT_TRUE(saw_pre_gc_frame);
  }

  ASSERT_TRUE(split_and_emit_bitcode(compile, &guard.files, &guard.count));
  ASSERT_EQ(compile->per_module_count, guard.count);

  bool checked_main = false;
  bool checked_summer = false;
  for(size_t i = 0; i < guard.count; i++)
  {
    auto buf = llvm::MemoryBuffer::getFile(guard.files[i]);
    ASSERT_TRUE(bool(buf)) << guard.files[i];
    llvm::LLVMContext bc_ctx;
    auto parsed = llvm::parseBitcodeFile(buf.get()->getMemBufferRef(), bc_ctx);
    ASSERT_TRUE(bool(parsed)) << llvm::toString(parsed.takeError());
    llvm::Module& m = **parsed;
    ASSERT_FALSE(llvm::verifyModule(m, &llvm::errs())) << guard.files[i];

    for(auto& fn : m)
    {
      if(!fn.isDeclaration() && fn.getName().starts_with("Main$tag_run") &&
        !fn.getName().ends_with("__send"))
      {
        checked_main = true;
        bool saw_fib = false;
        for(auto& bb : fn)
        {
          for(auto& inst : bb)
          {
            if(auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst))
              if(auto* val_fn =
                llvm::dyn_cast<llvm::Function>(store->getValueOperand()))
                EXPECT_FALSE(val_fn->getName().starts_with("gc_trace_frame"));
            if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
            {
              EXPECT_FALSE(pony::isGcRecord(*call));
              EXPECT_EQ(nullptr, call->getMetadata(PONY_MD_GC_FRAME));
              if(auto* callee = call->getCalledFunction())
              {
                EXPECT_FALSE(callee->getName().ends_with(".gc"))
                  << callee->getName().str();
                if(callee->getName().starts_with("summer$Summer$val_fib_"))
                {
                  saw_fib = true;
                  EXPECT_TRUE(callee->hasFnAttribute(PONY_ATTR_GC_ALLOC_FREE));
                }
              }
            }
          }
        }
        EXPECT_TRUE(saw_fib);
      }
      if(!fn.isDeclaration() &&
        fn.getName().starts_with("summer$Summer$val_fib_") &&
        !fn.getName().ends_with(".gc"))
      {
        checked_summer = true;
        EXPECT_TRUE(fn.hasFnAttribute(PONY_ATTR_GC_ALLOC_FREE));
      }
    }
  }
  EXPECT_TRUE(checked_main);
  EXPECT_TRUE(checked_summer);
}

TEST_F(CodegenOptimisationTest, SharedGcTraceFrameStaysSinglePostLink)
{
  const char* src =
    "class Bar\n"
    "  let y: U64 = 1\n"
    "class Foo\n"
    "  var x: U64 = 0\n"
    "  var last: (Foo | None) = None\n"
    "  fun \\noinline\\ ref work(other: Foo, s: Bar val, n: U64): U64 =>\n"
    "    var i: U64 = 0\n"
    "    var acc: U64 = 0\n"
    "    while i < n do\n"
    "      let t: Foo = Foo\n"
    "      t.x = i\n"
    "      last = t\n"
    "      acc = acc + x + other.x + t.x + s.y\n"
    "      i = i + 1\n"
    "    end\n"
    "    acc\n"
    "actor Main\n"
    "  var out: U64 = 0\n"
    "  new create(env: Env) => run()\n"
    "  be run() =>\n"
    "    let a: Foo = Foo\n"
    "    let b: Foo = Foo\n"
    "    let s: Bar val = recover val Bar end\n"
    "    a.work(b, s, 1)\n"
    "    a.work(b, s, 2)\n"
    "    a.work(b, s, 3)\n"
    "    a.work(b, s, 4)\n"
    "    out = a.x + b.x + s.y\n";

  auto prepare = [&](llvm::Module& m)
  {
    size_t tracers = 0;
    for(auto& fn : m)
    {
      if(!fn.isDeclaration() && fn.getName().contains("gc_trace_frame"))
      {
        fn.setLinkage(llvm::GlobalValue::PrivateLinkage);
        tracers++;
      }
    }
    EXPECT_EQ(1u, tracers);
  };

  DO(post_link(src, [&](llvm::Module& m, Lto)
  {
    size_t tracers = 0;
    for(auto& fn : m)
      if(!fn.isDeclaration() && fn.getName().contains("gc_trace_frame"))
        tracers++;
    EXPECT_EQ(1u, tracers);

    llvm::Function* run = nullptr;
    for(auto& fn : m)
      if(!fn.isDeclaration() && fn.getName().starts_with("Main$tag_run") &&
        !fn.getName().ends_with("__send"))
        run = &fn;
    ASSERT_NE(nullptr, run);

    size_t gc_calls = 0;
    size_t mapped_calls = 0;
    for(auto& bb : *run)
      for(auto& inst : bb)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(auto* callee = call->getCalledFunction())
            if(callee->getName().contains("_work_") &&
              callee->getName().ends_with(".gc"))
            {
              gc_calls++;
              if(call->getOperandBundle("deopt").has_value() &&
                call->getFnAttr("statepoint-id").getValueAsString() == "1")
                mapped_calls++;
            }
    EXPECT_EQ(4u, gc_calls);

    if(target_is_linux(opt.triple) && target_is_x86(opt.triple) &&
      !target_is_ilp32(opt.triple))
    {
      EXPECT_TRUE(run->hasGC());
      EXPECT_EQ(4u, mapped_calls);
      auto* layouts = m.getNamedMetadata("pony.gc.layouts");
      ASSERT_NE(nullptr, layouts);
      EXPECT_EQ(1u, layouts->getNumOperands());
    }
  }, RootCopies::made, Modules::all, prepare));
}

// The stack slots in `fn` that a volatile store of the type descriptor named
// `descriptor` writes into. Codegen writes an object's type descriptor with a
// volatile store, which no pass removes, so these are the slots of the objects
// of that type, or the part of such a slot that holds the descriptor.
static std::set<llvm::Value*> descriptor_slots(llvm::Function& fn,
  const char* descriptor)
{
  std::set<llvm::Value*> slots;
  for(auto& block : fn)
    for(auto& inst : block)
      if(auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst))
        if(store->isVolatile() &&
          store->getValueOperand()->getName() == descriptor)
        {
          llvm::Value* slot =
            llvm::getUnderlyingObject(store->getPointerOperand());
          if(llvm::isa<llvm::AllocaInst>(slot))
            slots.insert(slot);
        }
  return slots;
}

// The number of loads in `fn`, and of stores that aren't volatile, whose
// address is in a stack slot that descriptor_slots finds for `descriptor`.
// Only an address with a single underlying object is counted, so an access
// through a phi or a select of slot addresses is not counted.
static size_t object_slot_accesses(llvm::Function& fn, const char* descriptor)
{
  std::set<llvm::Value*> slots = descriptor_slots(fn, descriptor);
  size_t accesses = 0;
  for(auto& block : fn)
    for(auto& inst : block)
    {
      llvm::Value* address = nullptr;
      if(auto* load = llvm::dyn_cast<llvm::LoadInst>(&inst))
        address = load->getPointerOperand();
      else if(auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst))
        address = store->isVolatile() ? nullptr : store->getPointerOperand();
      if(address != nullptr &&
        slots.count(llvm::getUnderlyingObject(address)) > 0)
        accesses++;
    }
  return accesses;
}

// The number of loads, and of stores that aren't volatile, whose address is in
// a stack slot other than a root copy, in each loop of `fn` at depth 2 that has
// a finishing call. Sets `loops_found` to the number of such loops. Only an
// address with a single underlying object is counted.
static size_t inner_loop_slot_accesses(llvm::Function& fn, size_t* loops_found)
{
  llvm::DominatorTree tree(fn);
  llvm::LoopInfo loops(tree);
  std::set<llvm::Loop*> inner;
  for(auto& block : fn)
    for(auto& inst : block)
      if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
        if(pony::isGcFinishRoots(call->getCalledFunction()) &&
          loops.getLoopDepth(&block) == 2)
          inner.insert(loops.getLoopFor(&block));
  *loops_found = inner.size();
  size_t accesses = 0;
  for(llvm::Loop* loop : inner)
    for(llvm::BasicBlock* block : loop->blocks())
      for(auto& inst : *block)
      {
        llvm::Value* address = nullptr;
        if(auto* load = llvm::dyn_cast<llvm::LoadInst>(&inst))
          address = load->getPointerOperand();
        else if(auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst))
          address = store->isVolatile() ? nullptr : store->getPointerOperand();
        if(address == nullptr)
          continue;
        auto* slot = llvm::dyn_cast<llvm::AllocaInst>(
          llvm::getUnderlyingObject(address));
        if(slot != nullptr && !pony::isTraceOnlyRootCopy(slot))
          accesses++;
      }
  return accesses;
}

// A behavior Main.sum whose outer loop allocates a _Counter on each iteration
// and whose inner loop steps through it. The outer loop also allocates a _Row
// on the heap, so that the inner loop keeps its poll.
static const char* const counter_loops =
  "class _Counter\n"
  "  let _n: U64\n"
  "  var _i: U64 = 0\n"
  "  new create(n: U64) => _n = n\n"
  "  fun has_next(): Bool => _i < _n\n"
  "  fun ref next(): U64 => _i = _i + 1\n"
  "class _Row\n"
  "actor Main\n"
  "  var _rows: U64 = 3\n"
  "  var _row: _Row = _Row\n"
  "  var _total: U64 = 0\n"
  "  new create(env: Env) => sum()\n"
  "  be sum() =>\n"
  "    var t: U64 = 0\n"
  "    var i: U64 = 0\n"
  "    while i < _rows do\n"
  "      _row = _Row\n"
  "      let values = _Counter(i)\n"
  "      while values.has_next() do\n"
  "        t = t + (values.next() xor (t >> 3))\n"
  "      end\n"
  "      i = i + 1\n"
  "    end\n"
  "    _total = t";

TEST_F(CodegenOptimisationTest,
  PostLinkKeepsTheFieldsOfAnIteratorOnTheStackInRegisters)
{
  // Each iteration of the outer loop allocates an iterator, and the inner loop
  // steps through it. Nothing outside the behavior refers to the iterator, so
  // HeapToStack moves it to the stack. The outer loop also allocates a _Row on
  // the heap, so the inner loop keeps its poll. That poll traces the iterator
  // through a root copy, so the iterator's own address reaches no call. The
  // test checks that the inner loop has no load, and no store that isn't
  // volatile, into a stack slot other than a root copy. It also checks that the
  // behavior has no such load or store into the stack slot that holds the
  // iterator's type descriptor.
  auto inspect = [](llvm::Module& module, Lto)
  {
    // Main$tag_sum_o is the behavior's handler, not its send wrapper.
    llvm::Function* fn = module.getFunction("Main$tag_sum_o");
    ASSERT_NE(nullptr, fn);
    llvm::AllocaInst* copy = nullptr;
    size_t copies = 0;
    for(auto& inst : fn->getEntryBlock())
      if(auto* slot = llvm::dyn_cast<llvm::AllocaInst>(&inst))
        if(pony::isTraceOnlyRootCopy(slot))
        {
          copy = slot;
          copies++;
        }
    ASSERT_EQ(1u, copies);
    ASSERT_FALSE(descriptor_slots(*fn, "_Counter$Desc").empty());
    EXPECT_EQ(0u, object_slot_accesses(*fn, "_Counter$Desc"));
    // The finishing call that receives the copy is in the inner loop.
    llvm::DominatorTree tree(*fn);
    llvm::LoopInfo loops(tree);
    size_t finishes = 0;
    for(auto& block : *fn)
      for(auto& inst : block)
      {
        auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
        if(call == nullptr ||
          !pony::isGcFinishRoots(call->getCalledFunction()) ||
          llvm::none_of(call->args(),
            [&](llvm::Use& arg) { return arg.get() == copy; }))
          continue;
        EXPECT_EQ(2u, loops.getLoopDepth(&block));
        finishes++;
      }
    EXPECT_EQ(1u, finishes);
    size_t inner = 0;
    EXPECT_EQ(0u, inner_loop_slot_accesses(*fn, &inner));
    EXPECT_EQ(1u, inner);
  };
  DO(post_link(counter_loops, inspect));

  // Without root copies, the behavior loads or stores the iterator's fields in
  // the iterator's slot, and the inner loop loads or stores a stack slot.
  auto pinned = [](llvm::Module& module, Lto)
  {
    llvm::Function* fn = module.getFunction("Main$tag_sum_o");
    ASSERT_NE(nullptr, fn);
    EXPECT_LT(0u, object_slot_accesses(*fn, "_Counter$Desc"));
    size_t inner = 0;
    EXPECT_LT(0u, inner_loop_slot_accesses(*fn, &inner));
    EXPECT_EQ(1u, inner);
  };
  DO(post_link(counter_loops, pinned, RootCopies::skipped));
}

// Adds the stores in `fn` of the descriptor named `descriptor` to `on_stack`
// when they store into a stack slot, and to `elsewhere` otherwise.
static void count_descriptor_stores(llvm::Function& fn, const char* descriptor,
  size_t* on_stack, size_t* elsewhere)
{
  for(auto& block : fn)
    for(auto& inst : block)
      if(auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst))
        if(store->getValueOperand()->getName() == descriptor)
          (llvm::isa<llvm::AllocaInst>(llvm::getUnderlyingObject(
            store->getPointerOperand())) ? *on_stack : *elsewhere)++;
}

// Whether `fn` stores the descriptor named `descriptor` only into stack slots,
// at least once.
static bool stores_descriptor_only_on_the_stack(llvm::Function& fn,
  const char* descriptor)
{
  size_t on_stack = 0;
  size_t elsewhere = 0;
  count_descriptor_stores(fn, descriptor, &on_stack, &elsewhere);
  return on_stack > 0 && elsewhere == 0;
}

// Adds to `borrows` the number of borrows in `fn` of an object whose type
// descriptor is the one named `descriptor`, and to `stored` the number of those
// borrows that a store writes to memory. The volatile store with which codegen
// writes an object's type descriptor identifies the object.
static void count_borrows(llvm::Function& fn, const char* descriptor,
  size_t* borrows, size_t* stored)
{
  std::set<const llvm::Value*> objects;
  for(auto& block : fn)
    for(auto& inst : block)
      if(auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst))
        if(store->isVolatile() &&
          store->getValueOperand()->getName() == descriptor)
          objects.insert(llvm::getUnderlyingObject(store->getPointerOperand()));
  for(auto& block : fn)
    for(auto& inst : block)
    {
      auto* borrow = llvm::dyn_cast<llvm::CallInst>(&inst);
      if(borrow == nullptr || !pony::isGcRootBorrow(*borrow) ||
        objects.count(llvm::getUnderlyingObject(borrow->getArgOperand(0))) == 0)
        continue;
      (*borrows)++;
      for(llvm::User* user : borrow->users())
        if(auto* store = llvm::dyn_cast<llvm::StoreInst>(user))
          if(store->getValueOperand() == borrow)
            (*stored)++;
    }
}

TEST_F(CodegenOptimisationTest, PostLinkKeepsTheTailCallThatPollsForItsCaller)
{
  // climb makes garbage at every level and doesn't poll before it returns,
  // because it ends in a call to a recursive method's collecting copy, which
  // polls. drop doesn't allocate. The call must stay on the copy all the same,
  // or no poll runs while the recursion unwinds.
  struct { const char* name; const char* receiver; const char* debug; } cases[]
    = {
      {"direct", "", ""},
      {"dispatched", "_dropper.", ""},
      // Reach finds drop's call to climb, but the release build leaves it out.
      {"cycle only in debug", "",
        "    if Platform.debug() then climb(0) end\n"}};
  set_builtin(nullptr);
  for(auto& test : cases)
  {
    SCOPED_TRACE(test.name);
    std::string drop =
      "  fun \\noinline\\ ref drop(n: USize): USize =>\n"
      "    if n == 0 then return 0 end\n" + std::string(test.debug) +
      "    drop(n - 1)\n";
    std::string src =
      "actor Main\n"
      "  var _scratch: Array[U8] = Array[U8]\n"
      "  let _dropper: Dropper = Down\n"
      "  new create(env: Env) =>\n"
      "    run(env, env.args.size())\n"
      "  be run(env: Env, n: USize) =>\n"
      "    let level = climb(n)\n"
      "    env.out.print(level.string() + Up.drop(n).string())\n"
      "  fun ref climb(n: USize): USize =>\n"
      "    if n > 0 then\n"
      "      climb(n - 1)\n"
      "      _scratch = Array[U8].init(0, 1000)\n"
      "    end\n"
      "    " + std::string(test.receiver) + "drop(n)\n" + drop +
      "interface Dropper\n"
      "  fun ref drop(n: USize): USize\n"
      "class Down\n"
      "  fun \\noinline\\ ref drop(n: USize): USize =>\n"
      "    if n == 0 then return 0 end\n"
      "    drop(n - 1)\n"
      "class Up\n"
      "  fun \\noinline\\ ref drop(n: USize): USize =>\n"
      "    if n == 0 then return 1 end\n"
      "    drop(n - 1)\n";
    // The calls to drop in climb's copy, and in a dispatcher that isn't inlined
    // into it.
    auto inspect = [](llvm::Module& module, Lto)
    {
      size_t calls = 0;
      for(auto& function : module)
      {
        llvm::StringRef caller = function.getName();
        if(!(caller.contains("_climb_") && caller.ends_with(".gc")) &&
          !caller.ends_with(".gc.dispatch"))
          continue;
        for(auto& block : function)
          for(auto& inst : block)
          {
            auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
            if(call == nullptr || call->getCalledFunction() == nullptr)
              continue;
            llvm::StringRef name = call->getCalledFunction()->getName();
            if(!name.contains("_drop_"))
              continue;
            EXPECT_TRUE(name.contains(".gc"))
              << caller.str() << " calls " << name.str();
            calls++;
          }
      }
      EXPECT_GT(calls, 0u);
    };
    DO(post_link(src.c_str(), inspect, RootCopies::made, Modules::all));
  }
}

TEST_F(CodegenOptimisationTest, PostLinkKeepsATailCallToAMergedCopy)
{
  // The two instantiations of drop are equal. LLVM turns the copy of one into a
  // function that only calls the copy of the other. The calls come from another
  // package, so one of them reaches drop through that function. The copy polls
  // for its caller, as in PostLinkKeepsTheTailCallThatPollsForItsCaller.
  module_add_magic_src("dn",
    "primitive Down\n"
    "  fun \\noinline\\ drop[A: Any val](n: USize): USize =>\n"
    "    if n == 0 then return 0 end\n"
    "    drop[A](n - 1)\n", &opt);
  const char* src =
    "use \"dn\"\n"
    "actor Main\n"
    "  var _scratch: Array[U8] = Array[U8]\n"
    "  new create(env: Env) =>\n"
    "    run(env, env.args.size())\n"
    "  be run(env: Env, n: USize) =>\n"
    "    let a = climb_a(n)\n"
    "    let b = climb_b(n)\n"
    "    env.out.print(a.string() + b.string())\n"
    "  fun ref climb_a(n: USize): USize =>\n"
    "    if n > 0 then\n"
    "      climb_a(n - 1)\n"
    "      _scratch = Array[U8].init(0, 1000)\n"
    "    end\n"
    "    Down.drop[U8](n)\n"
    "  fun ref climb_b(n: USize): USize =>\n"
    "    if n > 0 then\n"
    "      climb_b(n - 1)\n"
    "      _scratch = Array[U8].init(0, 1000)\n"
    "    end\n"
    "    Down.drop[U64](n)";
  set_builtin(nullptr);
  auto inspect = [](llvm::Module& module, Lto)
  {
    size_t calls = 0;
    for(auto& function : module)
    {
      if(!function.getName().ends_with(".gc"))
        continue;
      for(auto& block : function)
        for(auto& inst : block)
        {
          auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
          if(call == nullptr || call->getCalledFunction() == nullptr)
            continue;
          llvm::StringRef name = call->getCalledFunction()->getName();
          if(!name.contains("_drop_"))
            continue;
          EXPECT_TRUE(name.ends_with(".gc"))
            << function.getName().str() << " calls " << name.str();
          calls++;
        }
    }
    EXPECT_GT(calls, 0u);
  };
  DO(post_link(src, inspect, RootCopies::made, Modules::all));
}

TEST_F(CodegenOptimisationTest, PostLinkMovesMemoryInTheOrdinaryMethod)
{
  // Array.remove moves the elements with llvm.memmove. Neither it nor drain
  // allocates, so the calls to drain go to the ordinary method, which has no
  // polls.
  const char* src =
    "class Shifter\n"
    "  fun \\noinline\\ drain(a: Array[U8] ref, k: USize) =>\n"
    "    var i: USize = 0\n"
    "    while i < k do\n"
    "      a.remove(0, 1)\n"
    "      i = i + 1\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(env, env.args.size())\n"
    "  be run(env: Env, k: USize) =>\n"
    "    let a = Array[U8].init(1, 100)\n"
    "    Shifter.drain(a, k)\n"
    "    env.out.print(a.size().string())";
  set_builtin(nullptr);
  auto inspect = [](llvm::Module& module, Lto)
  {
    size_t calls = 0;
    for(auto& function : module)
      for(auto& block : function)
        for(auto& inst : block)
        {
          auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
          if(call == nullptr || call->getCalledFunction() == nullptr)
            continue;
          llvm::StringRef name = call->getCalledFunction()->getName();
          if(!name.contains("_drain_"))
            continue;
          EXPECT_FALSE(name.contains(".gc"))
            << function.getName().str() << " calls " << name.str();
          calls++;
        }
    EXPECT_GT(calls, 0u);
  };
  DO(post_link(src, inspect, RootCopies::made, Modules::all));
}

// A program whose recursive method _rec keeps an object of `fields` U64 fields
// on the stack through a loop whose poll roots the object. No frame record
// holds the object, so SROA splits it when nothing else keeps it in memory.
// With its type descriptor, an object of 31 fields fills a 256-byte size class
// and one of 7 fields a 64-byte size class. HeapToStack gives the object a slot
// of its size class.
static std::string recursion_with_an_object(size_t fields)
{
  std::string declare;
  std::string create;
  std::string step;
  std::string sum;
  for(size_t i = 0; i < fields; i++)
  {
    std::string name = "f" + std::to_string(i);
    declare += "  var " + name + ": U64\n";
    create += "    " + name + " = n * " + std::to_string(i + 3) + "\n";
    step += "      b." + name + " = (b." + name + " * 7) + j.u64()\n";
    sum += " + b." + name;
  }
  return "use @pony_exitcode[None](code: I32)\n"
    "class Big\n" + declare +
    "  new create(n: U64) =>\n" + create +
    "primitive Opaque\n"
    "  fun \\noinline\\ apply(n: U64): U64 => (n * 2654435761) >> 7\n"
    "actor Worker\n"
    "  var _last: Array[U64] = Array[U64]\n"
    "  var _acc: U64 = 0\n"
    "  be go(depth: U64, k: USize) =>\n"
    "    _rec(depth, k)\n"
    "    if _acc == 12345 then @pony_exitcode(3) end\n"
    "  fun ref _rec(n: U64, k: USize) =>\n"
    "    if n > 0 then _rec(n - 1, k) end\n"
    "    let b = Big(n)\n"
    "    var j: USize = 0\n"
    "    while j < k do\n"
    "      _last = Array[U64].init(n, 4)\n" + step +
    "      j = j + 1\n"
    "    end\n"
    "    _acc = _acc + Opaque(n)" + sum + "\n"
    "actor Main\n"
    "  new create(env: Env) => Worker.go(100, 2)\n";
}

TEST_F(CodegenOptimisationTest, PostLinkMakesNoRootCopyInARecursion)
{
  // In each program, a recursive method keeps objects on the stack through a
  // loop whose poll roots them. A recursive method never has the
  // pony.never_recurses attribute, so CopyStackRoots doesn't change it: the
  // method's code is the same with and without the pass. In the last program,
  // the method recurses through an interface.

  // In each pipeline, skipping CopyStackRoots changes a behavior that gets a
  // root copy, so the runs below that skip the pass do skip it.
  {
    auto print_sum = [](std::vector<std::string>* texts)
    {
      return [texts](llvm::Module& module, Lto)
      {
        llvm::Function* fn = module.getFunction("Main$tag_sum_o");
        ASSERT_NE(nullptr, fn);
        std::string text;
        llvm::raw_string_ostream out(text);
        fn->print(out);
        texts->push_back(out.str());
      };
    };
    std::vector<std::string> made;
    std::vector<std::string> skipped;
    DO(post_link(counter_loops, print_sum(&made)));
    DO(post_link(counter_loops, print_sum(&skipped), RootCopies::skipped));
    ASSERT_EQ(2u, made.size());
    ASSERT_EQ(2u, skipped.size());
    EXPECT_NE(skipped[0], made[0]) << "full LTO";
    EXPECT_NE(skipped[1], made[1]) << "ThinLTO";
  }

  // Kept stays in memory, because bump receives its address. _rec recurses
  // before it makes either object, so no frame record holds them, and SROA
  // splits Free when nothing else keeps it in memory.
  const std::string kept_and_split =
    "class Kept\n"
    "  var a: U64 = 0\n"
    "  var b: U64 = 0\n"
    "  var c: U64 = 0\n"
    "  var d: U64 = 0\n"
    "  var e: U64 = 0\n"
    "  var g: U64 = 0\n"
    "  var h: U64 = 0\n"
    "  var i: U64 = 0\n"
    "  fun \\noinline\\ ref bump(x: U64) => a = a + x\n"
    "class Free\n"
    "  var x: U64\n"
    "  var y: U64\n"
    "  new create(n: U64) => x = n; y = n * 3\n"
    "actor Main\n"
    "  var _last: Array[U64] = Array[U64]\n"
    "  var _total: U64 = 0\n"
    "  new create(env: Env) => go(100)\n"
    "  be go(n: U64) => _rec(n)\n"
    "  fun \\noinline\\ ref _rec(n: U64) =>\n"
    "    if n > 0 then _rec(n - 1) end\n"
    "    let k = Kept\n"
    "    let f = Free(n)\n"
    "    var j: U64 = 0\n"
    "    while j < 2 do\n"
    "      _last = Array[U64].init(j, 4)\n"
    "      k.bump(j)\n"
    "      f.x = f.x + (j xor f.y)\n"
    "      j = j + 1\n"
    "    end\n"
    "    _total = _total + k.a + f.x\n";
  // When at most GUARDED_DEVIRT_MAX (src/libponyc/codegen/gencall.c) classes
  // implement an interface, codegen checks the receiver's type and calls each
  // class's method directly. So this program has five, one more than
  // GUARDED_DEVIRT_MAX. The visitor comes from a field that the constructor
  // sets from the program's arguments, so the call in _rec stays indirect. In a
  // loop that polls, such a call doesn't collect. So _rec calls visit in its
  // loop, and no frame record holds the Box.
  std::string visitors;
  for(const char* name : {"V1", "V2", "V3", "V4", "V5"})
    visitors += std::string("class ") + name + "\n"
      "  fun ref visit(main: Main ref, n: U64): U64 => main._rec(n)\n";
  const std::string recursion_through_an_interface =
    "class Box\n"
    "  var v: U64\n"
    "  new create(n: U64) => v = n\n"
    "interface Visitor\n"
    "  fun ref visit(main: Main ref, n: U64): U64\n" + visitors +
    "actor Main\n"
    "  var _last: Array[U64] = Array[U64]\n"
    "  var _total: U64 = 0\n"
    "  var _visitor: Visitor ref\n"
    "  new create(env: Env) =>\n"
    "    _visitor = match env.args.size()\n"
    "    | 0 => V1\n"
    "    | 1 => V2\n"
    "    | 2 => V3\n"
    "    | 3 => V4\n"
    "    else V5\n"
    "    end\n"
    "    go(100)\n"
    "  be go(n: U64) => _total = _rec(n)\n"
    "  fun ref _rec(n: U64): U64 =>\n"
    "    let b = Box(n)\n"
    "    var j: U64 = 0\n"
    "    var v: U64 = 0\n"
    "    while j < 2 do\n"
    "      _last = Array[U64].init(n, 4)\n"
    "      b.v = (b.v * 7) + j\n"
    "      if (j == 1) and (n > 0) then\n"
    "        v = _visitor.visit(this, n - 1)\n"
    "      end\n"
    "      j = j + 1\n"
    "    end\n"
    "    b.v + v\n";
  // How the method calls itself.
  enum class Recursion { direct, through_an_interface };
  struct Case
  {
    const char* name;
    std::string src;
    const char* method;
    std::vector<const char*> descriptors;
    // The descriptor of an object that the method's polls root and that no
    // frame record holds, so that nothing but the recursion keeps it from a
    // root copy.
    const char* split;
    // The size of the largest slot of the first descriptor's object, if the
    // test checks it.
    std::optional<uint64_t> slot_bytes;
    Recursion recursion;
  };
  const Case cases[] = {
    {"256-byte object", recursion_with_an_object(31), "Worker$ref__rec_",
      {"Big$Desc"}, "Big$Desc", 256, Recursion::direct},
    {"64-byte object", recursion_with_an_object(7), "Worker$ref__rec_",
      {"Big$Desc"}, "Big$Desc", 64, Recursion::direct},
    {"object kept in memory and an object that SROA splits", kept_and_split,
      "Main$ref__rec_", {"Kept$Desc", "Free$Desc"}, "Free$Desc", std::nullopt,
      Recursion::direct},
    {"recursion through an interface", recursion_through_an_interface,
      "Main$ref__rec_", {"Box$Desc"}, "Box$Desc", std::nullopt,
      Recursion::through_an_interface}};
  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    set_builtin(nullptr);
    // The text of the recursive method's ordinary function and collecting copy
    // after each pipeline. The method keeps its objects on the stack.
    auto print_into = [&](std::vector<std::string>* texts)
    {
      return [&c, texts](llvm::Module& module, Lto)
      {
        std::string text;
        llvm::raw_string_ostream out(text);
        bool polls_with_roots = false;
        size_t indirect_calls = 0;
        size_t self_calls = 0;
        uint64_t slot_bytes = 0;
        std::vector<size_t> on_stack(c.descriptors.size());
        std::vector<size_t> elsewhere(c.descriptors.size());
        for(auto& fn : module)
        {
          if(fn.isDeclaration() || !fn.getName().starts_with(c.method))
            continue;
          fn.print(out);
          for(auto& block : fn)
            for(auto& inst : block)
              if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
              {
                llvm::Function* callee = call->getCalledFunction();
                polls_with_roots |= pony::isGcFinishRoots(callee);
                if(callee == nullptr && !call->isInlineAsm())
                  indirect_calls++;
                else if(callee != nullptr &&
                  callee->getName().starts_with(c.method))
                  self_calls++;
              }
          for(size_t i = 0; i < c.descriptors.size(); i++)
            count_descriptor_stores(fn, c.descriptors[i], &on_stack[i],
              &elsewhere[i]);
          for(llvm::Value* slot : descriptor_slots(fn, c.descriptors[0]))
            slot_bytes = std::max(slot_bytes, llvm::cast<llvm::AllocaInst>(slot)
              ->getAllocationSize(module.getDataLayout())->getFixedValue());
        }
        EXPECT_TRUE(polls_with_roots);
        if(c.slot_bytes.has_value())
          EXPECT_EQ(*c.slot_bytes, slot_bytes);
        // The interface case recurses only through an indirect call.
        if(c.recursion == Recursion::through_an_interface)
        {
          EXPECT_LT(0u, indirect_calls);
          EXPECT_EQ(0u, self_calls);
        }
        for(size_t i = 0; i < c.descriptors.size(); i++)
        {
          EXPECT_LT(0u, on_stack[i]) << c.descriptors[i];
          EXPECT_EQ(0u, elsewhere[i]) << c.descriptors[i];
        }
        texts->push_back(out.str());
      };
    };
    // Before the post-link pipeline, the method borrows the object of c.split,
    // and no store writes such a borrow to memory, as into a frame record.
    auto no_stored_borrow = [&c](llvm::Module& module)
    {
      size_t borrows = 0;
      size_t stored = 0;
      for(auto& fn : module)
        if(!fn.isDeclaration() && fn.getName().starts_with(c.method))
          count_borrows(fn, c.split, &borrows, &stored);
      EXPECT_LT(0u, borrows) << c.split;
      EXPECT_EQ(0u, stored) << c.split;
    };
    std::vector<std::string> made;
    std::vector<std::string> skipped;
    DO(post_link(c.src.c_str(), print_into(&made), RootCopies::made,
      Modules::main, no_stored_borrow));
    DO(post_link(c.src.c_str(), print_into(&skipped), RootCopies::skipped));
    ASSERT_EQ(2u, made.size());
    ASSERT_EQ(2u, skipped.size());
    EXPECT_EQ(skipped[0], made[0]) << "full LTO";
    EXPECT_EQ(skipped[1], made[1]) << "ThinLTO";

    if(c.recursion != Recursion::through_an_interface)
      continue;
    // With the mark, the method gets a root copy. The call graph has no edge
    // for the indirect call, so only the mark keeps the pass out of this
    // recursion.
    auto mark = [&c](llvm::Module& module)
    {
      for(auto& fn : module)
        if(!fn.isDeclaration() && fn.getName().starts_with(c.method))
          fn.addFnAttr(PONY_ATTR_NEVER_RECURSES);
    };
    std::vector<size_t> marked_copies;
    auto count_copies = [&c, &marked_copies](llvm::Module& module, Lto)
    {
      size_t copies = 0;
      for(auto& fn : module)
        if(!fn.isDeclaration() && fn.getName().starts_with(c.method))
          for(auto& inst : fn.getEntryBlock())
            if(auto* slot = llvm::dyn_cast<llvm::AllocaInst>(&inst))
              copies += pony::isTraceOnlyRootCopy(slot) ? 1 : 0;
      marked_copies.push_back(copies);
    };
    DO(post_link(c.src.c_str(), count_copies, RootCopies::made, Modules::main,
      mark));
    ASSERT_EQ(2u, marked_copies.size());
    EXPECT_LT(0u, marked_copies[0]) << "full LTO";
    EXPECT_LT(0u, marked_copies[1]) << "ThinLTO";
  }
}

// The names of the type descriptors that the root copies in `fn` hold: each
// descriptor stored into a root copy, or into an object that a memcpy copies
// into a root copy.
static std::set<std::string> root_copy_descriptors(llvm::Function& fn)
{
  std::set<std::string> names;
  auto stored_into = [&](llvm::Value* slot)
  {
    for(auto& block : fn)
      for(auto& inst : block)
        if(auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst))
          if(llvm::getUnderlyingObject(store->getPointerOperand()) == slot &&
            store->getValueOperand()->getName().ends_with("$Desc"))
            names.insert(store->getValueOperand()->getName().str());
  };
  for(auto& inst : fn.getEntryBlock())
  {
    auto* slot = llvm::dyn_cast<llvm::AllocaInst>(&inst);
    if(slot == nullptr || !pony::isTraceOnlyRootCopy(slot))
      continue;
    stored_into(slot);
    for(auto& block : fn)
      for(auto& use : block)
        if(auto* memcpy = llvm::dyn_cast<llvm::MemCpyInst>(&use))
          if(llvm::getUnderlyingObject(memcpy->getRawDest()) == slot)
            stored_into(llvm::getUnderlyingObject(memcpy->getRawSource()));
  }
  return names;
}

TEST_F(CodegenOptimisationTest, PostLinkKeepsTheObjectsOfTheStackObjectModes)
{
  // The comments in _stack_iterator.pony, _reassigned_field.pony and
  // _nested_stack_objects.pony state that their objects are on the stack in an
  // optimized build. This test checks that HeapToStack moves those objects to
  // the stack, that _run has a root copy of the object that its poll roots, and
  // that _run doesn't load or store through the stack slot that holds that
  // object's type descriptor. If SROA splits the object, that slot holds only
  // the descriptor, and the check doesn't cover a field that SROA puts in a
  // slot of its own.
  struct Case
  {
    const char* file;
    const char* actor;
    const char* function;
    std::vector<const char*> descriptors;
    const char* root;
  };
  const Case cases[] = {
    {"_stack_iterator.pony", "_StackIterator", "_StackIterator$tag__run_o",
      {"ArrayValues_U64_val_Array_U64_val_ref$Desc"},
      "ArrayValues_U64_val_Array_U64_val_ref$Desc"},
    {"_reassigned_field.pony", "_ReassignedField",
      "_ReassignedField$tag__run_o", {"_Holder$Desc"}, "_Holder$Desc"},
    {"_nested_stack_objects.pony", "_NestedStackObjects",
      "_NestedStackObjects$tag__run_o", {"_Outer$Desc", "_Inner$Desc"},
      "_Outer$Desc"}};
  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.actor);
    std::string src;
    DO(midbehavior_mode({c.file}, c.actor, &src));
    auto inspect = [&](llvm::Module& module, Lto)
    {
      llvm::Function* fn = module.getFunction(c.function);
      ASSERT_NE(nullptr, fn);
      for(const char* descriptor : c.descriptors)
        EXPECT_TRUE(stores_descriptor_only_on_the_stack(*fn, descriptor))
          << descriptor;
      EXPECT_EQ(1u, root_copy_descriptors(*fn).count(c.root));
      EXPECT_EQ(0u, object_slot_accesses(*fn, c.root));
    };
    DO(post_link(src.c_str(), inspect, RootCopies::made, Modules::all));
  }
}

// A behavior that hashes the bytes of an array, which stays live across the
// loop, so the loop's poll has a root. The hash is a recurrence that the
// vectorizer doesn't take.
static const char* const rooted_hash_loop =
  "use @pony_exitcode[None](code: I32)\n"
  "actor Main\n"
  "  new create(env: Env) =>\n"
  "    hash(recover val Array[U8].init('a', env.args.size() * 64) end)\n"
  "  be hash(data: Array[U8] val) =>\n"
  "    var h: U64 = 0\n"
  "    var i: USize = 0\n"
  "    while i < data.size() do\n"
  "      try h = (h * 31) + data(i)?.u64() end\n"
  "      i = i + 1\n"
  "    end\n"
  "    @pony_exitcode(h.i32())\n";

// A behavior with a loop over numbers only, so the loop's poll has no roots.
// The recurrence has no closed form, the vectorizer doesn't take it, and the
// trip count is a parameter, so LLVM can't unroll the loop fully.
static const char* const rootless_loop =
  "use @pony_exitcode[None](code: I32)\n"
  "actor Main\n"
  "  new create(env: Env) =>\n"
  "    run(env.args.size())\n"
  "  be run(n: USize) =>\n"
  "    var s: U64 = 0\n"
  "    var i: USize = 0\n"
  "    while i < n do\n"
  "      s = s + (i.u64() xor (s >> 3))\n"
  "      i = i + 1\n"
  "    end\n"
  "    @pony_exitcode(s.i32())\n";

// A heap test: the compare of two fields of one object, at `first` and
// `second`, with the predicate that holds when no collection is due.
struct HeapTest
{
  int64_t first;
  int64_t second;
  llvm::CmpInst::Predicate no_collection;
};

// The offsets of the fields that the heap test of the stand-in poll reads: the
// bytes that the actor's heap uses, and the threshold for its next collection.
static const int64_t stand_in_used = 16;
static const int64_t stand_in_next = 24;
static const HeapTest stand_in_heap_test{stand_in_used, stand_in_next,
  llvm::CmpInst::ICMP_ULE};

// Runs codegen_stamp_target_attrs on `module`, as ponyc does on the module that
// it merges the runtime's bitcode into.
static void stamp_target_attrs(llvm::Module& module, compile_t* c)
{
  // The function reads the module and the context from `c`, and reads the
  // per-module states when there are any.
  compile_t stamped = *c;
  stamped.context = llvm::wrap(&module.getContext());
  stamped.module = llvm::wrap(&module);
  stamped.per_module_count = 0;
  codegen_stamp_target_attrs(&stamped);
}

// Links the functions in the IR text `ir` into `module`.
static void link_ir(llvm::Module& module, const std::string& ir)
{
  // The module's context discards value names and so can't read IR text. Parse
  // the text in a context of its own and move it across as bitcode.
  llvm::LLVMContext text_context;
  llvm::SMDiagnostic diagnostic;
  auto text = llvm::parseAssemblyString(ir, diagnostic, text_context);
  ASSERT_NE(nullptr, text) << diagnostic.getMessage().str();
  std::string bitcode;
  llvm::raw_string_ostream out(bitcode);
  llvm::WriteBitcodeToFile(*text, out);
  out.flush();
  auto linked = llvm::parseBitcodeFile(
    llvm::MemoryBufferRef(bitcode, "stand_in"), module.getContext());
  ASSERT_TRUE(bool(linked)) << llvm::toString(linked.takeError());
  (*linked)->setDataLayout(module.getDataLayout());
  (*linked)->setTargetTriple(module.getTargetTriple());
  ASSERT_FALSE(llvm::Linker::linkModules(module, std::move(*linked)));
}

// Stands in for the runtime's ponyint_gc_actor and ponyint_gc_poll, which the
// module of a post-link test only declares: ponyint_gc_actor loads the current
// actor from the context, and ponyint_gc_poll runs a heap test on that actor
// before calling ponyint_gc_begin_mark, which stays a declaration.
static void define_stand_in_poll(llvm::Module& module)
{
  std::string ir = R"(
    declare ptr @ponyint_gc_begin_mark(ptr, ptr)
    define ptr @ponyint_gc_actor(ptr %ctx) {
    entry:
      %current = getelementptr inbounds i8, ptr %ctx, i64 8
      %actor = load ptr, ptr %current
      ret ptr %actor
    }
    define ptr @ponyint_gc_poll(ptr %ctx, ptr %frame, ptr %actor) {
    entry:
      %used.field = getelementptr inbounds i8, ptr %actor, i64 )" +
    std::to_string(stand_in_used) + R"(
      %used = load i64, ptr %used.field
      %next.field = getelementptr inbounds i8, ptr %actor, i64 )" +
    std::to_string(stand_in_next) + R"(
      %next = load i64, ptr %next.field
      %grown = icmp ugt i64 %used, %next
      br i1 %grown, label %mark, label %idle
    mark:
      %marking = call ptr @ponyint_gc_begin_mark(ptr %ctx, ptr %frame)
      ret ptr %marking
    idle:
      ret ptr null
    }
  )";
  link_ir(module, ir);
}

// Stands in for the runtime's ponyint_gc_native_store, which the module of a
// post-link test only declares. Like the real one, it uses the address as an
// integer. The call in it shows where a check got inlined.
static void define_stand_in_store_check(llvm::Module& module)
{
  link_ir(module, R"(
    declare void @store_check_stand_in(i64)
    define void @ponyint_gc_native_store(ptr %address) {
      %integer = ptrtoint ptr %address to i64
      call void @store_check_stand_in(i64 %integer)
      ret void
    }
  )");
}

// The methods of "other" only get inlined into Main's at link time.
TEST_F(CodegenOptimisationTest, PostLinkRemovesStoreChecksOnlyOfNewObjects)
{
  const char* other =
    "class val Payload\n"
    "  let x: U64\n"
    "  new val create(x': U64) => x = x'\n"
    "struct Slot\n"
    "  var a: Payload\n"
    "  new create(a': Payload) => a = a'\n"
    "  fun ref set(a': Payload) => a = a'\n"
    "primitive Slots\n"
    "  fun make(p: Payload): Slot => Slot(p)\n"
    "  fun \\noinline\\ fill(s: Slot, p: Payload, n: USize) =>\n"
    "    var i: USize = 0\n"
    "    while i < n do\n"
    "      s.set(p)\n"
    "      i = i + 1\n"
    "    end\n";
  const char* src =
    "use \"other\"\n"
    "use @foreign_slot[NullablePointer[Slot]]()\n"
    "actor Main\n"
    "  let _p: Payload = Payload(1)\n"
    "  let _q: Payload = Payload(2)\n"
    "  let _kept: Slot = Slot(Payload(3))\n"
    "  new create(env: Env) => run(env, env.args.size())\n"
    "  be run(env: Env, n: USize) =>\n"
    "    Slots.fill(_kept, _p, n)\n"
    "    let t = new_set(n) + new_returned(n) + old_kept(n) + old_foreign(n)\n"
    "    env.out.print(t.string())\n"
    "  fun \\noinline\\ new_set(n: USize): U64 =>\n"
    "    let s = Slot(_p)\n"
    "    s.set(if n == 1 then _p else _q end)\n"
    "    s.a.x\n"
    "  fun \\noinline\\ new_returned(n: USize): U64 =>\n"
    "    let s = Slots.make(_p)\n"
    "    s.a = if n == 1 then _p else _q end\n"
    "    s.a.x\n"
    "  fun \\noinline\\ ref old_kept(n: USize): U64 =>\n"
    "    _kept.set(if n == 1 then _p else _q end)\n"
    "    _kept.a.x\n"
    "  fun \\noinline\\ old_foreign(n: USize): U64 =>\n"
    "    try\n"
    "      let s = @foreign_slot()()?\n"
    "      s.set(if n == 1 then _p else _q end)\n"
    "      s.a.x\n"
    "    else\n"
    "      0\n"
    "    end";
  module_add_magic_src("other", other, &opt);
  set_builtin(nullptr);
  // ThinLTO gives a function that it imports the second linkage, and drops its
  // body after the inliner.
  for(auto linkage : {llvm::GlobalValue::ExternalLinkage,
    llvm::GlobalValue::AvailableExternallyLinkage})
  {
    SCOPED_TRACE(linkage == llvm::GlobalValue::ExternalLinkage ?
      "defined" : "imported");
    auto prepare = [&](llvm::Module& module)
    {
      ASSERT_NO_FATAL_FAILURE(define_stand_in_store_check(module));
      auto* check = module.getFunction("ponyint_gc_native_store");
      ASSERT_NE(nullptr, check);
      ASSERT_FALSE(check->isDeclaration());
      check->setLinkage(linkage);
      // `inspect` proves nothing unless the setter still has its check here.
      size_t setters = 0;
      for(auto& function : module)
        if(function.getName().contains("Slot$ref_set_"))
          setters += count_store_checks(function);
      EXPECT_EQ(1u, setters);
    };
    auto inspect = [](llvm::Module& module, Lto)
    {
      struct { const char* name; bool checked; } methods[] = {
        {"_new_set_", false}, {"_new_returned_", false}, {"_old_kept_", true},
        {"_old_foreign_", true}, {"_fill_", true}};
      for(auto& method : methods)
      {
        SCOPED_TRACE(method.name);
        // LLVM merges the copies of a method for each receiver capability. All
        // but one only call the other.
        size_t inlined = 0;
        size_t found = 0;
        for(auto& function : module)
        {
          if(function.isDeclaration() ||
            !function.getName().contains(method.name))
            continue;
          found++;
          for(auto& inst : llvm::instructions(function))
            if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
              if(auto* callee = call->getCalledFunction())
                inlined += callee->getName() == "store_check_stand_in";
          if(!method.checked)
            EXPECT_EQ(0u, count_alloc_calls(function));
          EXPECT_EQ(0u, count_store_checks(function));
        }
        EXPECT_EQ(method.checked, inlined > 0);
        EXPECT_GT(found, 0u);
      }
    };
    DO(post_link(src, inspect, RootCopies::made, Modules::all, prepare));
  }
}

// Runs `passes` on a module read from the IR text `ir`.
static std::unique_ptr<llvm::Module> run_on_ir(llvm::LLVMContext& context,
  const char* ir, llvm::ModulePassManager& passes)
{
  llvm::SMDiagnostic err;
  auto module = llvm::parseAssemblyString(ir, err, context);
  EXPECT_NE(nullptr, module) << err.getMessage().str();
  if(module == nullptr)
    return nullptr;
  llvm::PassBuilder PB;
  llvm::LoopAnalysisManager LAM;
  llvm::FunctionAnalysisManager FAM;
  llvm::CGSCCAnalysisManager CGAM;
  llvm::ModuleAnalysisManager MAM;
  PB.registerModuleAnalyses(MAM);
  PB.registerCGSCCAnalyses(CGAM);
  PB.registerFunctionAnalyses(FAM);
  PB.registerLoopAnalyses(LAM);
  PB.crossRegisterProxies(LAM, FAM, CGAM, MAM);
  passes.run(*module, MAM);
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  return module;
}

TEST_F(CodegenOptimisationTest, KeepsStoreChecksThatInliningCanDecide)
{
  const char* ir = R"(
    define void @ponyint_gc_native_store(ptr %address) { ret void }
    define ptr @method(ptr %s) #0 { ret ptr %s }
    declare ptr @c_function()
    define void @argument(ptr %s) {
      %field = getelementptr inbounds i8, ptr %s, i64 8
      call void @ponyint_gc_native_store(ptr %field)
      ret void
    }
    define void @method_result(ptr %s) {
      %r = call ptr @method(ptr %s)
      call void @ponyint_gc_native_store(ptr %r)
      ret void
    }
    define ptr @runtime_function() { ret ptr null }
    define void @runtime_result() {
      %r = call ptr @runtime_function()
      call void @ponyint_gc_native_store(ptr %r)
      ret void
    }
    define void @method_result_in_loop(ptr %s, i1 %more) {
    entry:
      br label %body
    body:
      %r = call ptr @method(ptr %s)
      call void @ponyint_gc_native_store(ptr %r)
      br i1 %more, label %body, label %done
    done:
      ret void
    }
    define void @method_result_before_loop(ptr %s, i1 %more) {
    entry:
      %r = call ptr @method(ptr %s)
      br label %body
    body:
      call void @ponyint_gc_native_store(ptr %r)
      br i1 %more, label %body, label %done
    done:
      ret void
    }
    define void @c_result() {
      %r = call ptr @c_function()
      call void @ponyint_gc_native_store(ptr %r)
      ret void
    }
    define void @loaded(ptr %s) {
      %p = load ptr, ptr %s
      call void @ponyint_gc_native_store(ptr %p)
      ret void
    }
    define void @argument_in_loop(ptr %s, i1 %more) {
    entry:
      br label %body
    body:
      call void @ponyint_gc_native_store(ptr %s)
      br i1 %more, label %body, label %done
    done:
      ret void
    }
    attributes #0 = { "pony.generated" }
  )";
  llvm::LLVMContext context;
  llvm::ModulePassManager passes;
  passes.addPass(pony::KeepNativeStoreChecks());
  auto module = run_on_ir(context, ir, passes);
  ASSERT_NE(nullptr, module);
  struct { const char* name; bool kept; } functions[] = {{"argument", true},
    {"method_result", true}, {"c_result", false}, {"loaded", false},
    {"argument_in_loop", false}, {"runtime_result", false},
    {"method_result_in_loop", true}, {"method_result_before_loop", false}};
  for(auto& function : functions)
  {
    SCOPED_TRACE(function.name);
    size_t checks = 0;
    for(auto& inst : llvm::instructions(*module->getFunction(function.name)))
    {
      auto* check = pony::as_native_store_check(inst);
      if(check == nullptr)
        continue;
      checks++;
      EXPECT_EQ(function.kept, check->isNoInline());
    }
    EXPECT_EQ(1u, checks);
  }
}

TEST_F(CodegenOptimisationTest, InlinesKeptStoreChecksAndHoistsWhatItCan)
{
  // The address is the same in each iteration, so LICM can move the cast and
  // the comparison out of the loop.
  const char* ir = R"(
    declare void @slow()
    define void @ponyint_gc_native_store(ptr %address) {
      %integer = ptrtoint ptr %address to i64
      %null = icmp eq i64 %integer, 0
      br i1 %null, label %set, label %done
    set:
      call void @slow()
      br label %done
    done:
      ret void
    }
    define void @loop(ptr %s, ptr %v, i64 %n) {
    entry:
      br label %body
    body:
      %i = phi i64 [ 0, %entry ], [ %j, %body ]
      call void @ponyint_gc_native_store(ptr %s) noinline
      store ptr %v, ptr %s
      %j = add i64 %i, 1
      %more = icmp ult i64 %j, %n
      br i1 %more, label %body, label %done
    done:
      ret void
    }
    define void @not_kept(ptr %s) {
      call void @ponyint_gc_native_store(ptr %s)
      ret void
    }
  )";
  llvm::LLVMContext context;
  llvm::ModulePassManager passes;
  passes.addPass(llvm::createModuleToFunctionPassAdaptor(
    pony::InlineNativeStoreChecks()));
  auto module = run_on_ir(context, ir, passes);
  ASSERT_NE(nullptr, module);
  // KeepNativeStoreChecks didn't mark this one, so the pass leaves it.
  EXPECT_EQ(1u, count_store_checks(*module->getFunction("not_kept")));
  auto& loop = *module->getFunction("loop");
  EXPECT_EQ(0u, count_store_checks(loop));
  llvm::DominatorTree dominators(loop);
  llvm::LoopInfo loops(dominators);
  EXPECT_EQ(1u, loops.getLoopsInPreorder().size());
  size_t casts = 0;
  for(auto& inst : llvm::instructions(loop))
  {
    if(!llvm::isa<llvm::PtrToIntInst>(&inst))
      continue;
    casts++;
    EXPECT_EQ(nullptr, loops.getLoopFor(inst.getParent()));
  }
  EXPECT_GT(casts, 0u);
}

// The function in `module` whose name starts with `prefix`, that has a loop
// that polls.
static llvm::Function* function_with_polled_loop(llvm::Module& module,
  const char* prefix)
{
  for(auto& fn : module)
  {
    if(fn.isDeclaration() || !fn.getName().starts_with(prefix))
      continue;
    for(const PolledLoop& loop : polled_loops_of(fn))
      if(loop.polls())
        return &fn;
  }
  return nullptr;
}

// The value that `value` copies through any number of freezes.
static llvm::Value* through_freeze(llvm::Value* value)
{
  while(auto* freeze = llvm::dyn_cast<llvm::FreezeInst>(value))
    value = freeze->getOperand(0);
  return value;
}

// The compare whose branch selects whether `loop` runs, and the predicate that
// holds when the program goes on toward the loop.
struct EntryCompare
{
  llvm::ICmpInst* compare = nullptr;
  llvm::CmpInst::Predicate toward_loop = llvm::CmpInst::BAD_ICMP_PREDICATE;
};

// The compare is the condition of the first conditional branch on the way into
// `loop`, through any freezes. The way in starts at the loop's one predecessor
// outside the loop and goes back through blocks that each have one
// predecessor.
static EntryCompare entry_compare(llvm::Loop* loop)
{
  llvm::BasicBlock* from = loop->getHeader();
  for(llvm::BasicBlock* pred = loop->getLoopPredecessor(); pred != nullptr;
    from = pred, pred = pred->getSinglePredecessor())
  {
    auto* branch = llvm::dyn_cast<llvm::CondBrInst>(pred->getTerminator());
    if(branch == nullptr)
      continue;
    EntryCompare entry;
    entry.compare = llvm::dyn_cast<llvm::ICmpInst>(
      through_freeze(branch->getCondition()));
    if(entry.compare != nullptr)
      entry.toward_loop = branch->getSuccessor(0) == from ?
        entry.compare->getPredicate() :
        entry.compare->getInversePredicate();
    return entry;
  }
  return {};
}

// When `value` is a plain load of a field of an object, returns the object
// and sets `*offset` to the field's offset. Returns null otherwise.
static const llvm::Value* loaded_field(llvm::Value* value, int64_t* offset,
  const llvm::DataLayout& layout)
{
  auto* load = llvm::dyn_cast<llvm::LoadInst>(value);
  if(load == nullptr || !load->isSimple())
    return nullptr;
  *offset = 0;
  return llvm::GetPointerBaseWithConstantOffset(load->getPointerOperand(),
    *offset, layout);
}

// Whether `value` is a plain load of the field at `offset` of `*object`. Sets
// `*object` when it is null.
static bool loads_field(llvm::Value* value, int64_t offset,
  const llvm::Value** object, const llvm::DataLayout& layout)
{
  int64_t found = 0;
  const llvm::Value* base = loaded_field(value, &found, layout);
  if(base == nullptr || found != offset ||
    (*object != nullptr && *object != base))
    return false;
  *object = base;
  return true;
}

// Whether `compare`, with the predicate `predicate`, is `test` with the
// predicate that holds when no collection is due.
static bool is_no_collection_compare(llvm::ICmpInst* compare,
  llvm::CmpInst::Predicate predicate, const HeapTest& test,
  const llvm::DataLayout& layout)
{
  llvm::Value* first = compare->getOperand(0);
  llvm::Value* second = compare->getOperand(1);
  const llvm::Value* object = nullptr;
  if(!loads_field(first, test.first, &object, layout))
  {
    std::swap(first, second);
    predicate = llvm::CmpInst::getSwappedPredicate(predicate);
  }
  object = nullptr;
  return loads_field(first, test.first, &object, layout) &&
    loads_field(second, test.second, &object, layout) &&
    predicate == test.no_collection;
}

// Whether the heap test `test` selects `loop`, and `loop` runs when no
// collection is due.
static bool entered_when_no_collection_is_due(llvm::Loop* loop,
  const HeapTest& test, const llvm::DataLayout& layout)
{
  EntryCompare entry = entry_compare(loop);
  return entry.compare != nullptr && is_no_collection_compare(entry.compare,
    entry.toward_loop, test, layout);
}

// Checks the result of a post-link pipeline on a function `fn` with a loop
// that polls. In full LTO, `fn` has a copy of a loop without its poll, with
// runtime unrolling turned off, which runs when the heap test `test` finds
// that no collection is due. When `ponyint_gc_actor` is already outside the
// loop, ThinLTO's pipeline doesn't run UnswitchPolledLoops and turns off
// runtime unrolling on no loop of `fn`. Neither leaves the pass's tag.
static void expect_copy_only_in_full_lto(llvm::Module& module, bool full_lto,
  bool unswitched, llvm::Function* fn, const HeapTest& test)
{
  ASSERT_NE(nullptr, fn);
  EXPECT_FALSE(polled_loop_tag_left(module));
  llvm::DominatorTree dominators(*fn);
  llvm::LoopInfo info(dominators);
  bool copy = false;
  for(llvm::Loop* loop : info.getLoopsInPreorder())
  {
    PolledLoop facts = polled_loop_facts(loop, info);
    if(facts.polls() || !full_lto)
      EXPECT_FALSE(facts.runtime_unroll_disabled);
    if(!facts.polls() && facts.runtime_unroll_disabled)
    {
      copy = true;
      EXPECT_TRUE(entered_when_no_collection_is_due(loop, test,
        module.getDataLayout()));
    }
  }
  EXPECT_EQ(full_lto, unswitched);
  EXPECT_EQ(full_lto, copy);
}

// The number of conditional branches in each loop of `fn` that doesn't poll
// and has runtime unrolling turned off.
static std::vector<size_t> branches_in_copies(llvm::Function& fn)
{
  llvm::DominatorTree dominators(fn);
  llvm::LoopInfo info(dominators);
  std::vector<size_t> counts;
  for(llvm::Loop* loop : info.getLoopsInPreorder())
  {
    PolledLoop facts = polled_loop_facts(loop, info);
    if(facts.polls() || !facts.runtime_unroll_disabled)
      continue;
    size_t branches = 0;
    for(llvm::BasicBlock* block : loop->blocks())
      branches += llvm::isa<llvm::CondBrInst>(block->getTerminator());
    counts.push_back(branches);
  }
  return counts;
}

TEST_F(CodegenOptimisationTest,
  PostLinkGivesAPolledLoopACopyWithoutRuntimeUnrolling)
{
  // Modules::all links the builtin package's module, which defines the Array
  // methods that the loop calls, so that LLVM can inline them. In full LTO,
  // the copy has no bounds check: its only conditional branch leaves the loop.
  set_builtin(nullptr);
  auto inspect = [&](llvm::Module& module, Lto lto)
  {
    llvm::Function* fn = function_with_polled_loop(module, "Main$");
    expect_copy_only_in_full_lto(module, lto == Lto::full, unswitched, fn,
      stand_in_heap_test);
    if(fn != nullptr)
      for(size_t branches : branches_in_copies(*fn))
        EXPECT_EQ(1u, branches);
  };
  DO(post_link(rooted_hash_loop, inspect, RootCopies::made, Modules::all,
    define_stand_in_poll));
}

TEST_F(CodegenOptimisationTest, PostLinkGivesARootlessPolledLoopACopy)
{
  set_builtin(nullptr);
  auto inspect = [&](llvm::Module& module, Lto lto)
  {
    llvm::Function* fn = function_with_polled_loop(module, "Main$");
    ASSERT_NE(nullptr, fn);
    // The loop's poll has no roots: it calls ponyint_gc_finish directly.
    for(const PolledLoop& loop : polled_loops_of(*fn))
      EXPECT_FALSE(loop.finishing_call);
    expect_copy_only_in_full_lto(module, lto == Lto::full, unswitched, fn,
      stand_in_heap_test);
  };
  DO(post_link(rootless_loop, inspect, RootCopies::made, Modules::all,
    define_stand_in_poll));
}

// Expects `fn` to have a loop without a poll, with runtime unrolling turned
// off, which runs when the heap test `test` finds that no collection is due.
// The vectorizer also turns off runtime unrolling on the loops that it makes.
static void expect_copy_of_polled_loop(llvm::Module& module, llvm::Function* fn,
  const HeapTest& test)
{
  ASSERT_NE(nullptr, fn);
  EXPECT_FALSE(polled_loop_tag_left(module));
  llvm::DominatorTree dominators(*fn);
  llvm::LoopInfo info(dominators);
  bool copy = false;
  for(llvm::Loop* loop : info.getLoopsInPreorder())
  {
    PolledLoop facts = polled_loop_facts(loop, info);
    copy |= !facts.polls() && facts.runtime_unroll_disabled &&
      entered_when_no_collection_is_due(loop, test, module.getDataLayout());
  }
  EXPECT_TRUE(copy);
}

// A midbehavior-gc loop mode with a loop that can't allocate: the files that
// it needs, its actor, and the function of its _run.
struct LoopMode
{
  std::vector<const char*> files;
  const char* actor;
  const char* function;
};

static const LoopMode loop_modes_with_a_copy[] = {
  {{"_link.pony", "_loop_entry.pony"}, "_LoopEntry", "_LoopEntry$tag__run_o"},
  {{"_link.pony", "_nested_loop_entry.pony"}, "_NestedLoopEntry",
    "_NestedLoopEntry$tag__run_o"},
  {{"_link.pony", "_allocating_outer_loop.pony"}, "_AllocatingOuterLoop",
    "_AllocatingOuterLoop$tag__run_o"},
  {{"_rootless_loop_entry.pony"}, "_RootlessLoopEntry",
    "_RootlessLoopEntry$tag__run_o"}};

TEST_F(CodegenOptimisationTest,
  PostLinkGivesACopyInEachLoopModeWithALoopThatCantAllocate)
{
  // In full LTO, a loop of each mode's _run gets a copy without its poll.
  for(const LoopMode& mode : loop_modes_with_a_copy)
  {
    SCOPED_TRACE(mode.actor);
    std::string src;
    DO(midbehavior_mode(mode.files, mode.actor, &src));
    auto inspect = [&](llvm::Module& module, Lto lto)
    {
      if(lto != Lto::full)
        return;
      EXPECT_TRUE(unswitched);
      expect_copy_of_polled_loop(module, module.getFunction(mode.function),
        stand_in_heap_test);
    };
    DO(post_link(src.c_str(), inspect, RootCopies::made, Modules::all,
      define_stand_in_poll));
  }
}

// The number of polls and heap tests in `fn` outside the blocks in `skipped`:
// calls to ponyint_gc_poll, and compares like `test`.
static size_t count_heap_tests(llvm::Function& fn, const HeapTest& test,
  const std::set<llvm::BasicBlock*>& skipped = {})
{
  size_t count = 0;
  for(auto& block : fn)
  {
    if(skipped.count(&block) != 0)
      continue;
    for(auto& inst : block)
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if(call != nullptr && call->getCalledFunction() != nullptr)
        count += call->getCalledFunction()->getName() == "ponyint_gc_poll";
    }
    for(auto& inst : block)
    {
      auto* compare = llvm::dyn_cast<llvm::ICmpInst>(&inst);
      if(compare == nullptr)
        continue;
      for(auto predicate : {compare->getPredicate(),
        compare->getInversePredicate()})
      {
        count += is_no_collection_compare(compare, predicate, test,
          fn.getDataLayout());
      }
    }
  }
  return count;
}

// A recursive method. The poll at the entry of its collecting copy covers the
// exit poll of the path for 0. The recursive call covers the exit poll of the
// other path. That path stores what the call returned, so LLVM can't turn the
// recursion into a loop.
static const char* const exit_polls =
  "class Walker\n"
  "  var keep: Array[U8] = Array[U8]\n"
  "  var last: USize = 0\n"
  "  fun \\noinline\\ ref rec(n: USize): USize =>\n"
  "    if n == 0 then\n"
  "      0\n"
  "    else\n"
  "      if n == 5 then keep = Array[U8].init(1, 64) end\n"
  "      let r = rec(n - 1)\n"
  "      last = r\n"
  "      r + 1\n"
  "    end\n"

  "actor Main\n"
  "  new create(env: Env) => run(9)\n"
  "  be run(n: USize) =>\n"
  "    let w = Walker\n"
  "    let r = w.rec(n)\n"
  "    report(r + w.last + w.keep.size())\n"
  "  be report(n: USize) => None\n";

// Checks that the collecting copy of `rec` in exit_polls has only its entry
// poll and the one after its ordinary recursive call.
static void expect_only_the_entry_poll(llvm::Module& module,
  const HeapTest& test)
{
  const char* name = "Walker$ref_rec_ZZ_.gc";
  llvm::Function* fn = module.getFunction(name);
  ASSERT_NE(nullptr, fn);
  EXPECT_EQ(1u, count_calls(*fn, name));

  const char* ordinary = "Walker$ref_rec_ZZ";
  ASSERT_EQ(1u, count_calls(*fn, ordinary));
  std::set<llvm::BasicBlock*> after_ordinary;
  llvm::DominatorTree dominators(*fn);
  for(auto& block : *fn)
    for(auto& inst : block)
      if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
        if(call->getCalledFunction() != nullptr &&
          call->getCalledFunction()->getName() == ordinary)
          for(auto& other : *fn)
            if(dominators.dominates(&block, &other))
              after_ordinary.insert(&other);
  EXPECT_EQ(1u, count_heap_tests(*fn, test, after_ordinary));
  EXPECT_EQ(2u, count_heap_tests(*fn, test));
}

TEST_F(CodegenOptimisationTest, PostLinkRemovesTheExitPollsOfACollectingCopy)
{
  set_builtin(nullptr);
  auto inspect = [](llvm::Module& module, Lto)
  {
    expect_only_the_entry_poll(module, stand_in_heap_test);
  };
  DO(post_link(exit_polls, inspect, RootCopies::made, Modules::all,
    define_stand_in_poll));
}

TEST_F(CodegenOptimisationTest, PostLinkRemovesAHeapTestRightAfterAPoll)
{
  // Nothing in the loops allocates on the heap. So the outermost loop's poll
  // covers the middle loop's poll and the heap test in front of the inner loop.
  const char* src =
    "actor W\n"
    "  var _rows: Array[Array[U64]] = Array[Array[U64]]\n"

    "  new create(n: USize) =>\n"
    "    var i: USize = 0\n"
    "    while i < n do\n"
    "      _rows.push(Array[U64].init(i.u64(), n))\n"
    "      i = i + 1\n"
    "    end\n"

    "  be nested(reps: USize) =>\n"
    "    var t: U64 = 0\n"
    "    var r: USize = 0\n"
    "    while r < reps do\n"
    "      for row in _rows.values() do\n"
    "        for x in row.values() do t = t + (x xor r.u64()) end\n"
    "      end\n"
    "      r = r + 1\n"
    "    end\n"
    "    report(t)\n"
    "  be report(t: U64) => None\n"

    "actor Main\n"
    "  new create(env: Env) => W(3).nested(10)\n";

  set_builtin(nullptr);
  auto inspect = [](llvm::Module& module, Lto)
  {
    llvm::Function* fn = module.getFunction("W$tag_nested_pZo");
    ASSERT_NE(nullptr, fn);
    EXPECT_EQ(1u, count_heap_tests(*fn, stand_in_heap_test));
  };
  DO(post_link(src, inspect, RootCopies::made, Modules::all,
    define_stand_in_poll));
}

// Adds the message of each error that `info` reports to the vector of strings
// at `errors`.
static void collect_errors(const llvm::DiagnosticInfo* info, void* errors)
{
  if(info->getSeverity() != llvm::DS_Error)
    return;
  std::string message;
  llvm::raw_string_ostream stream(message);
  llvm::DiagnosticPrinterRawOStream printer(stream);
  info->print(printer);
  static_cast<std::vector<std::string>*>(errors)->push_back(message);
}

TEST_F(CodegenOptimisationTest, PostLinkReportsAFalseNoallocInAPolledLoop)
{
  // UnswitchPolledLoops accepts a call to a function marked \noalloc\ in a
  // loop that polls. _Make.array is marked \noalloc\ but allocates the array
  // that it returns. The pipeline that runs UnswitchPolledLoops must report
  // that as an error, which fails the link.
  const char* src =
    "use @pony_exitcode[None](code: I32)\n"
    "primitive _Make\n"
    "  fun \\noinline, noalloc\\ array(x: U64): Array[U64] =>\n"
    "    Array[U64].init(x, 8)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(env.args.size())\n"
    "  be run(n: USize) =>\n"
    "    var s: U64 = 0\n"
    "    var i: USize = 0\n"
    "    while i < n do\n"
    "      s = s + _Make.array(i.u64()).size().u64()\n"
    "      i = i + 1\n"
    "    end\n"
    "    @pony_exitcode(s.i32())\n";
  set_builtin(nullptr);
  std::vector<std::string> errors;
  auto prepare = [&](llvm::Module& module)
  {
    errors.clear();
    module.getContext().setDiagnosticHandlerCallBack(collect_errors, &errors);
    define_stand_in_poll(module);
  };
  auto inspect = [&](llvm::Module& module, Lto lto)
  {
    module.getContext().setDiagnosticHandlerCallBack(nullptr, nullptr);
    if(lto != Lto::full)
      return;
    EXPECT_TRUE(unswitched);
    bool reported = false;
    for(const std::string& error : errors)
      reported |= error.find("_Make") != std::string::npos &&
        error.find("noalloc") != std::string::npos;
    EXPECT_TRUE(reported);
  };
  DO(post_link(src, inspect, RootCopies::made, Modules::all, prepare));
}

#if PONY_RUNTIME_BITCODE
// The facts that PostLinkWorksWithTheRealRuntimePoll reads from
// ponyint_gc_poll in the runtime's bitcode.
struct RuntimePoll
{
  // Whether ponyint_gc_poll calls ponyint_assert_fail.
  bool asserts = false;
  // Whether a sanitizer instruments ponyint_gc_poll.
  bool sanitized = false;
  // Whether the first conditional branch of ponyint_gc_poll is a heap test: a
  // compare of two fields of one object, with one side on which the poll
  // returns null. When it is, `heap_test` is that compare.
  bool has_heap_test = false;
  HeapTest heap_test{0, 0, llvm::CmpInst::BAD_ICMP_PREDICATE};
};

// Whether a function returns null when it goes from `from` to `to` and then
// on through unconditional branches.
static bool returns_null(llvm::BasicBlock* from, llvm::BasicBlock* to)
{
  for(size_t steps = 0; steps < 16; steps++)
  {
    auto* jump = llvm::dyn_cast<llvm::UncondBrInst>(to->getTerminator());
    if(jump == nullptr)
      break;
    from = to;
    to = jump->getSuccessor();
  }
  auto* ret = llvm::dyn_cast<llvm::ReturnInst>(to->getTerminator());
  if(ret == nullptr || ret->getReturnValue() == nullptr)
    return false;
  llvm::Value* value = ret->getReturnValue();
  if(auto* phi = llvm::dyn_cast<llvm::PHINode>(value))
  {
    int index = phi->getBasicBlockIndex(from);
    value = index < 0 ? nullptr : phi->getIncomingValue(index);
  }
  return llvm::isa_and_nonnull<llvm::ConstantPointerNull>(value);
}

// Reads the facts of RuntimePoll from ponyint_gc_poll in the runtime's
// bitcode.
static void read_runtime_poll(RuntimePoll* facts)
{
  llvm::LLVMContext context;
  llvm::SMDiagnostic diagnostic;
  auto runtime = llvm::getLazyIRFileModule(PONY_RUNTIME_BITCODE_PATH,
    diagnostic, context);
  ASSERT_NE(nullptr, runtime) << PONY_RUNTIME_BITCODE_PATH << ": "
    << diagnostic.getMessage().str();
  llvm::Function* poll = runtime->getFunction("ponyint_gc_poll");
  ASSERT_NE(nullptr, poll);
  llvm::Error error = poll->materialize();
  ASSERT_FALSE(bool(error)) << llvm::toString(std::move(error));
  facts->sanitized = poll->hasFnAttribute(llvm::Attribute::SanitizeAddress) ||
    poll->hasFnAttribute(llvm::Attribute::SanitizeThread);
  for(auto& block : *poll)
  {
    for(auto& inst : block)
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if(call == nullptr || call->getCalledFunction() == nullptr)
        continue;
      llvm::StringRef name = call->getCalledFunction()->getName();
      if(name == "ponyint_assert_fail")
        facts->asserts = true;
      if(name.starts_with("__ubsan_handle_"))
        facts->sanitized = true;
    }
  }
  const llvm::DataLayout& layout = runtime->getDataLayout();
  for(auto& block : *poll)
  {
    auto* branch = llvm::dyn_cast<llvm::CondBrInst>(block.getTerminator());
    if(branch == nullptr)
      continue;
    auto* compare = llvm::dyn_cast<llvm::ICmpInst>(branch->getCondition());
    if(compare == nullptr)
      return;
    int64_t offsets[2];
    const llvm::Value* object = nullptr;
    for(unsigned i = 0; i < 2; i++)
    {
      const llvm::Value* base = loaded_field(compare->getOperand(i),
        &offsets[i], layout);
      if(base == nullptr || (object != nullptr && object != base))
        return;
      object = base;
    }
    for(unsigned side = 0; side < 2; side++)
    {
      if(!returns_null(&block, branch->getSuccessor(side)))
        continue;
      facts->has_heap_test = true;
      facts->heap_test = {offsets[0], offsets[1], side == 0 ?
        compare->getPredicate() : compare->getInversePredicate()};
    }
    return;
  }
}

// Links the runtime's bitcode into `module` and runs codegen_set_runtime_attrs
// and codegen_stamp_target_attrs on it, as ponyc does when it finds
// libponyrt.bc. The bitcode is built for its own CPU and features and can
// carry no-builtin attributes. Either can stop LLVM from inlining a runtime
// function into program code.
static void link_runtime(llvm::Module& module, compile_t* c)
{
  llvm::SMDiagnostic diagnostic;
  auto runtime = llvm::parseIRFile(PONY_RUNTIME_BITCODE_PATH, diagnostic,
    module.getContext());
  ASSERT_NE(nullptr, runtime) << PONY_RUNTIME_BITCODE_PATH << ": "
    << diagnostic.getMessage().str();
  runtime->setDataLayout(module.getDataLayout());
  runtime->setTargetTriple(module.getTargetTriple());
  ASSERT_FALSE(llvm::Linker::linkModules(module, std::move(runtime)));
  // codegen_set_runtime_attrs reads the module and the context from `c`.
  compile_t linked = *c;
  linked.context = llvm::wrap(&module.getContext());
  linked.module = llvm::wrap(&module);
  codegen_set_runtime_attrs(&linked);
  stamp_target_attrs(module, c);
}

// HeapToStack reads the size of an object from the call that allocates it. LLVM
// can remove that argument if the function is local to the program. A static
// link can make a runtime function local, but not one that is marked `used`.
TEST_F(CodegenOptimisationTest, RuntimeAllocatorsStayExternalInAStaticLink)
{
  auto buffer = llvm::MemoryBuffer::getFile(PONY_RUNTIME_BITCODE_PATH);
  ASSERT_TRUE(!!buffer) << PONY_RUNTIME_BITCODE_PATH;
  auto bitcode = llvm::getBitcodeFileContents(**buffer);
  ASSERT_TRUE(!!bitcode) << llvm::toString(bitcode.takeError());
  auto symtab = llvm::irsymtab::readBitcode(*bitcode);
  ASSERT_TRUE(!!symtab) << llvm::toString(symtab.takeError());

  std::set<std::string> kept;
  for(const auto& symbol : symtab->TheReader.symbols())
    if(symbol.isUsed())
      kept.insert(symbol.getIRName().str());

  for(const char* name :
    {"pony_alloc", "pony_alloc_small", "pony_alloc_small_shared_start"})
    EXPECT_EQ(1u, kept.count(name)) << name;
}
#endif

TEST_F(CodegenOptimisationTest, StampMarksEachModuleForBranchTracking)
{
  const char* src =
    "use \"pkg\"\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Other()";
  add_module("pkg", "primitive Other\n  fun apply() => None\n");
  TEST_COMPILE(src);

  // The value of the flag, or -1 if the module doesn't have it.
  auto flag = [](LLVMModuleRef module) -> int64_t
  {
    auto* value = llvm::mdconst::extract_or_null<llvm::ConstantInt>(
      llvm::unwrap(module)->getModuleFlag("cf-protection-branch"));
    return (value == nullptr) ? -1 : value->getSExtValue();
  };

  ASSERT_GT(compile->per_module_count, 1u);

  char* saved_triple = compile->opt->triple;
  char linux_x86[] = "x86_64-unknown-linux-gnu";
  char openbsd[] = "x86_64-unknown-openbsd7.9";
  char openbsd_arm64[] = "aarch64-unknown-openbsd7.9";

  for(char* triple : {linux_x86, openbsd_arm64, openbsd})
  {
    SCOPED_TRACE(triple);
    compile->opt->triple = triple;

    // The main module gets this when the runtime's bitcode is linked into it.
    if(triple == openbsd)
      llvm::unwrap(compile->per_module_states[0].module)->addModuleFlag(
        llvm::Module::Min, "cf-protection-branch", 0u);

    codegen_stamp_target_attrs(compile);
    int64_t expected = (triple == openbsd) ? 1 : -1;

    for(size_t i = 0; i < compile->per_module_count; i++)
      EXPECT_EQ(expected, flag(compile->per_module_states[i].module)) << i;
  }

  compile->opt->triple = saved_triple;
}

TEST_F(CodegenOptimisationTest, StampRemovesNoBuiltinAttributes)
{
  // OpenBSD's clang adds no-builtin-malloc and the like; -fno-builtin adds
  // no-builtins. A function of the program stands in for a runtime function.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";
  TEST_COMPILE(src);
  llvm::Module& module = *llvm::unwrap(compile->module);
  llvm::Function* marked = nullptr;
  llvm::CallBase* call = nullptr;
  for(llvm::Function& fn : module)
  {
    if(fn.isDeclaration())
      continue;
    for(llvm::BasicBlock& block : fn)
      for(llvm::Instruction& inst : block)
        if(call == nullptr)
          call = llvm::dyn_cast<llvm::CallBase>(&inst);
    if(call != nullptr)
    {
      marked = &fn;
      break;
    }
  }
  ASSERT_NE(nullptr, marked);
  marked->addFnAttr("no-builtin-malloc");
  marked->addFnAttr("no-builtins");
  marked->addFnAttr("no-builtin");
  marked->addFnAttr("no-builtin-");
  marked->addFnAttr("no-builtinsx");
  marked->addFnAttr("pony-test-keep", "1");
  call->addFnAttr(llvm::Attribute::NoBuiltin);
  call->addFnAttr(llvm::Attribute::get(module.getContext(),
    "no-builtin-calloc"));
  codegen_stamp_target_attrs(compile);
  for(llvm::Function& fn : module)
  {
    if(fn.isDeclaration())
      continue;
    for(const llvm::Attribute& attr : fn.getAttributes().getFnAttrs())
    {
      if(!attr.isStringAttribute())
        continue;
      llvm::StringRef key = attr.getKindAsString();
      EXPECT_FALSE((key == "no-builtins") || ((key.size() > 11) &&
        key.starts_with("no-builtin-")))
        << fn.getName().str() << " keeps " << key.str();
    }
  }
  // Keys that LLVM doesn't read as no-builtin attributes stay, and so do the
  // attributes of calls.
  EXPECT_TRUE(marked->hasFnAttribute("no-builtin"));
  EXPECT_TRUE(marked->hasFnAttribute("no-builtin-"));
  EXPECT_TRUE(marked->hasFnAttribute("no-builtinsx"));
  EXPECT_EQ("1",
    marked->getFnAttribute("pony-test-keep").getValueAsString().str());
  EXPECT_TRUE(call->isNoBuiltin());
  EXPECT_TRUE(call->hasFnAttr("no-builtin-calloc"));
}

// Whether `fn` has a loop without a poll and with runtime unrolling turned
// off: a copy that UnswitchPolledLoops made.
static bool has_copy_of_polled_loop(llvm::Function& fn)
{
  llvm::DominatorTree dominators(fn);
  llvm::LoopInfo info(dominators);
  for(llvm::Loop* loop : info.getLoopsInPreorder())
  {
    PolledLoop facts = polled_loop_facts(loop, info);
    if(!facts.polls() && facts.runtime_unroll_disabled)
      return true;
  }
  return false;
}

TEST_F(CodegenOptimisationTest, PostLinkInlinesAStampedPollWithNoBuiltins)
{
  // A poll that carries no-builtin attributes, as each function of the
  // runtime's bitcode does on OpenBSD, doesn't inline into the loop, so the
  // loop gets no copy. After stamping, it inlines and the loop gets a copy.
  set_builtin(nullptr);
  for(bool stamped : {false, true})
  {
    SCOPED_TRACE(stamped ? "stamped" : "not stamped");
    auto prepare = [&](llvm::Module& module)
    {
      define_stand_in_poll(module);
      for(const char* name : {"ponyint_gc_poll", "ponyint_gc_actor"})
      {
        llvm::Function* fn = module.getFunction(name);
        ASSERT_NE(nullptr, fn) << name;
        fn->addFnAttr("no-builtin-malloc");
        fn->addFnAttr("no-builtins");
      }
      if(stamped)
        stamp_target_attrs(module, compile);
    };
    auto inspect = [&](llvm::Module& module, Lto lto)
    {
      llvm::Function* fn = function_with_polled_loop(module, "Main$");
      if(stamped)
      {
        ASSERT_NE(nullptr, fn);
        EXPECT_EQ(0u, count_calls(*fn, "ponyint_gc_actor"));
        expect_copy_only_in_full_lto(module, lto == Lto::full, unswitched, fn,
          stand_in_heap_test);
        return;
      }
      ASSERT_NE(nullptr, fn);
      EXPECT_FALSE(has_copy_of_polled_loop(*fn));
    };
    DO(post_link(rootless_loop, inspect, RootCopies::made, Modules::all,
      prepare));
  }
}

// Expects that `module` has a function for which pony::isAllocationFunction
// holds, and that no such function only reads memory.
static void expect_no_read_only_allocation_function(llvm::Module& module)
{
  size_t allocation_functions = 0;
  for(llvm::Function& fn : module)
  {
    if(!pony::isAllocationFunction(&fn))
      continue;
    allocation_functions++;
    EXPECT_FALSE(fn.onlyReadsMemory()) << fn.getName().str();
  }
  EXPECT_GE(allocation_functions, 1u);
}

TEST_F(CodegenOptimisationTest, MarksNoAllocationFunctionReadOnly)
{
  // UnswitchPolledLoops, RemoveCoveredPolls and RemoveIdlePolls accept a call
  // to a function that only reads memory. LLVM can infer that a function is
  // read-only when it writes no memory and calls only read-only functions. So a
  // read-only allocation function could let a loop that allocates get a copy
  // without its poll, or lose its poll.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    None";
  TEST_COMPILE(src);
  llvm::Module& module = *llvm::unwrap(compile->module);
  {
    SCOPED_TRACE("the program's module");
    expect_no_read_only_allocation_function(module);
  }
#if PONY_RUNTIME_BITCODE
  {
    SCOPED_TRACE("linked with the runtime's bitcode");
    ASSERT_NO_FATAL_FAILURE(link_runtime(module, compile));
    expect_no_read_only_allocation_function(module);
  }
#endif
}

TEST_F(CodegenOptimisationTest, RuntimePollMarkersStayNoInline)
{
#if !PONY_RUNTIME_BITCODE
  GTEST_SKIP() << "this build makes no runtime bitcode";
#else
  llvm::LLVMContext context;
  llvm::SMDiagnostic diagnostic;
  auto runtime = llvm::parseIRFile(PONY_RUNTIME_BITCODE_PATH, diagnostic,
    context);
  ASSERT_NE(nullptr, runtime) << PONY_RUNTIME_BITCODE_PATH << ": "
    << diagnostic.getMessage().str();

  auto* finish = runtime->getFunction("ponyint_gc_finish");
  ASSERT_NE(nullptr, finish);
  EXPECT_FALSE(finish->isDeclaration());
  EXPECT_TRUE(finish->hasFnAttribute(llvm::Attribute::NoInline));

  auto* become = runtime->getFunction("ponyint_become");
  ASSERT_NE(nullptr, become);
  EXPECT_FALSE(become->isDeclaration());
  EXPECT_TRUE(become->hasFnAttribute(llvm::Attribute::NoInline));

  auto* poll = runtime->getFunction("ponyint_gc_poll");
  ASSERT_NE(nullptr, poll);
  ASSERT_FALSE(poll->isDeclaration());

  size_t begin_mark_calls = 0;
  for(auto& inst : llvm::instructions(*poll))
  {
    auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
    if(call == nullptr)
      continue;
    auto* callee = call->getCalledFunction();
    if(callee == nullptr)
      continue;
    llvm::StringRef name = callee->getName();
    if(name == "ponyint_gc_begin_mark" ||
      name.starts_with("ponyint_gc_begin_mark."))
    {
      begin_mark_calls++;
      EXPECT_FALSE(callee->isDeclaration()) << name.str();
      EXPECT_TRUE(callee->hasFnAttribute(llvm::Attribute::NoInline))
        << name.str();
    }
  }
  EXPECT_GT(begin_mark_calls, 0u);
#endif
}

TEST_F(CodegenOptimisationTest, PostLinkWorksWithTheRealRuntimePoll)
{
#if !PONY_RUNTIME_BITCODE
  GTEST_SKIP() << "this build makes no runtime bitcode";
#else
  RuntimePoll runtime_poll;
  ASSERT_NO_FATAL_FAILURE(read_runtime_poll(&runtime_poll));
  // A sanitizer build of ponyc instruments the runtime bitcode, and no other
  // build does, so the skip below can't hide this test in a normal build.
#if defined(USE_ADDRESS_SANITIZER) || defined(USE_THREAD_SANITIZER)
  EXPECT_TRUE(runtime_poll.sanitized);
#elif !defined(PONY_SANITIZER)
  EXPECT_FALSE(runtime_poll.sanitized);
#endif
  if(runtime_poll.asserts)
  {
    GTEST_SKIP() << "the runtime bitcode keeps its asserts, and in "
      "ponyint_gc_poll they come before the heap test";
  }
  if(runtime_poll.sanitized)
  {
    GTEST_SKIP() << "a sanitizer instruments the runtime bitcode, and in "
      "ponyint_gc_poll its checks come before the heap test";
  }
  ASSERT_TRUE(runtime_poll.has_heap_test);
  // UnswitchPolledLoops makes a copy only while the heap test is the first
  // branch of ponyint_gc_poll, as a compare of two plain loads.
  // RemoveCoveredPolls also needs at most one branch on the actor's flags
  // between the heap test and the collection. This test runs the pipelines on
  // programs linked with the runtime's bitcode.
  auto prepare = [&](llvm::Module& module)
  {
    link_runtime(module, compile);
  };
  {
    SCOPED_TRACE("rooted_hash_loop");
    set_builtin(nullptr);
    auto inspect = [&](llvm::Module& module, Lto lto)
    {
      if(lto != Lto::full)
        return;
      expect_copy_only_in_full_lto(module, true, unswitched,
        function_with_polled_loop(module, "Main$"), runtime_poll.heap_test);
    };
    DO(post_link(rooted_hash_loop, inspect, RootCopies::made, Modules::all,
      prepare));
  }
  {
    SCOPED_TRACE("exit_polls");
    TearDown();
    SetUp();
    set_builtin(nullptr);
    auto inspect = [&](llvm::Module& module, Lto)
    {
      expect_only_the_entry_poll(module, runtime_poll.heap_test);
    };
    DO(post_link(exit_polls, inspect, RootCopies::made, Modules::all,
      prepare));
  }
  struct StepCase
  {
    const char* name;
    const char* before_loops;
    const char* in_loop;
    // The number of heap tests in `step`. `more` allows a higher number.
    size_t heap_tests;
    bool more;
  };
  const StepCase steps[] = {
    // RemoveIdlePolls removes the polls of a copy that never allocates.
    {"idle", "", "", 0, false},
    {"allocates", "    a = Array[USize](n)\n", "", 1, false},
    // pony_triggergc sets heap.next_gc to request a collection. So a copy that
    // calls it keeps its polls, and a poll before it doesn't cover the inner
    // loop's poll.
    {"requests", "", "      @pony_triggergc(@pony_ctx())\n", 2, true},
    {"allocates and requests", "    a = Array[USize](n)\n",
      "      @pony_triggergc(@pony_ctx())\n", 2, true},
  };
  for(const StepCase& c : steps)
  {
    SCOPED_TRACE(c.name);
    TearDown();
    SetUp();
    set_builtin(nullptr);
    std::string src =
      "use @pony_ctx[Pointer[None]]()\n"
      "use @pony_triggergc[None](ctx: Pointer[None])\n"
      "class W\n"
      "  var s: USize = 0\n"
      "  var a: Array[USize] = Array[USize]\n"
      "  fun next(j: USize): USize => j + 1\n"
      "  fun \\noinline\\ ref step(n: USize) =>\n"
      + std::string(c.before_loops) +
      "    var i: USize = 0\n"
      "    while i < n do\n" + c.in_loop +
      "      var j: USize = 0\n"
      "      while j < n do\n"
      "        s = (s * 31) + j\n"
      "        j = next(j)\n"
      "      end\n"
      "      i = i + 1\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) => run(9)\n"
      "  be run(n: USize) =>\n"
      "    let w = W\n"
      "    w.step(n)\n"
      "    report(w.s)\n"
      "  be report(n: USize) => None\n";
    auto inspect = [&](llvm::Module& module, Lto)
    {
      size_t count = 0;
      bool found = false;
      for(llvm::Function& fn : module)
      {
        if(!fn.getName().starts_with("W$ref_step"))
          continue;
        found = true;
        count += count_heap_tests(fn, runtime_poll.heap_test);
      }
      EXPECT_TRUE(found);
      if(c.more)
        EXPECT_LE(c.heap_tests, count);
      else
        EXPECT_EQ(c.heap_tests, count);
    };
    DO(post_link(src.c_str(), inspect, RootCopies::made, Modules::all,
      prepare));
  }
  for(const LoopMode& mode : loop_modes_with_a_copy)
  {
    SCOPED_TRACE(mode.actor);
    std::string src;
    DO(midbehavior_mode(mode.files, mode.actor, &src));
    auto inspect = [&](llvm::Module& module, Lto lto)
    {
      if(lto != Lto::full)
        return;
      EXPECT_TRUE(unswitched);
      expect_copy_of_polled_loop(module, module.getFunction(mode.function),
        runtime_poll.heap_test);
    };
    DO(post_link(src.c_str(), inspect, RootCopies::made, Modules::all,
      prepare));
  }
  {
    SCOPED_TRACE("hoists_real_runtime_gc_actor");
    TearDown();
    SetUp();
    set_builtin(nullptr);
    const char* src =
      "use @opaque_step[USize](i: USize)\n"
      "class Helper\n"
      "  fun ref work(n: USize): USize =>\n"
      "    var total: USize = 0\n"
      "    var i: USize = 0\n"
      "    while i < n do\n"
      "      total = total + @opaque_step(i)\n"
      "      i = i + 1\n"
      "    end\n"
      "    total\n"
      "  fun \\noinline\\ ref rec(n: USize, acc: USize): USize =>\n"
      "    if n == 0 then acc else rec(n - 1, acc + @opaque_step(n)) end\n"
      "actor Main\n"
      "  var out: USize = 0\n"
      "  new create(env: Env) => run(100)\n"
      "  be run(n: USize) =>\n"
      "    let h = Helper\n"
      "    var i: USize = 0\n"
      "    while i < n do\n"
      "      let w = h.work(n)\n"
      "      out = out + @opaque_step(i) + w\n"
      "      i = i + 1\n"
      "    end\n"
      "    let r = h.rec(n, 0)\n"
      "    out = out + r\n";
    auto inspect = [&](llvm::Module& module, Lto)
    {
      const llvm::DataLayout& dl = module.getDataLayout();
      auto check_hoisted = [&](llvm::Function& fn, size_t min_checked)
      {
        EXPECT_EQ(0u, count_calls(fn, "ponyint_gc_actor"))
          << fn.getName().str();
        EXPECT_EQ(0u, count_calls(fn, "ponyint_gc_poll")) << fn.getName().str();
        EXPECT_EQ(0u, count_calls(fn, "pony_ctx")) << fn.getName().str();
        llvm::DominatorTree dom(fn);
        llvm::LoopInfo loops(dom);
        size_t checked = 0;
        for(llvm::Loop* loop : loops.getLoopsInPreorder())
        {
          for(llvm::BasicBlock* block : loop->blocks())
          {
            if(loops.getLoopFor(block) != loop)
              continue;
            auto* br = llvm::dyn_cast<llvm::CondBrInst>(block->getTerminator());
            if(br == nullptr)
              continue;
            auto* cmp = llvm::dyn_cast<llvm::ICmpInst>(br->getCondition());
            if(cmp == nullptr)
              continue;
            const llvm::Value* actor = nullptr;
            bool matched =
              loads_field(cmp->getOperand(0), runtime_poll.heap_test.first,
                &actor, dl) &&
              loads_field(cmp->getOperand(1), runtime_poll.heap_test.second,
                &actor, dl);
            if(!matched)
            {
              actor = nullptr;
              matched =
                loads_field(cmp->getOperand(1), runtime_poll.heap_test.first,
                  &actor, dl) &&
                loads_field(cmp->getOperand(0), runtime_poll.heap_test.second,
                  &actor, dl);
            }
            if(matched)
            {
              checked++;
              auto* actor_load = llvm::dyn_cast_or_null<llvm::LoadInst>(actor);
              ASSERT_NE(nullptr, actor_load) << fn.getName().str();
              EXPECT_EQ(nullptr, loops.getLoopFor(actor_load->getParent()))
                << "real runtime actor load inside loop in "
                << fn.getName().str();
            }
          }
        }
        EXPECT_GE(checked, min_checked) << fn.getName().str();
      };
      llvm::Function* run_be = nullptr;
      llvm::Function* work_gc = nullptr;
      llvm::Function* rec_gc = nullptr;
      for(auto& fn : module)
      {
        if(fn.isDeclaration())
          continue;
        llvm::StringRef name = fn.getName();
        if(name.starts_with("Main$tag_run_"))
          run_be = &fn;
        else if(name.starts_with("Helper$ref_work_") &&
          name.ends_with("_.gc"))
          work_gc = &fn;
        else if(name.starts_with("Helper$ref_rec_") && name.ends_with("_.gc"))
          rec_gc = &fn;
      }
      ASSERT_NE(nullptr, run_be);
      ASSERT_NE(nullptr, rec_gc);
      if(work_gc != nullptr)
      {
        check_hoisted(*run_be, 1);
        check_hoisted(*work_gc, 1);
      }
      else
      {
        check_hoisted(*run_be, 2);
      }
      check_hoisted(*rec_gc, 1);
    };
    DO(post_link(src, inspect, RootCopies::made, Modules::all, prepare));
  }
#endif
}

TEST_F(CodegenOptimisationTest, LoopPollsAfterLiteralAndLambdaShadowingOuterParam)
{
  const char* src =
    "class val Item\n"
    "  let v: U64\n"
    "  new val create(v': U64) => v = v'\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => run(Item(1), 42)\n"
    "  be run(items: Item val, n: U64) =>\n"
    "    let o = object\n"
    "      let items: Item val = items\n"
    "      fun get(): U64 => items.v\n"
    "    end\n"
    "    let f = {()(items): U64 => items.v}\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      sink(Array[U64])\n"
    "      i = i + 1\n"
    "    end\n"
    "    sink_u64(o.get() + f() + items.v)\n"
    "  fun sink(a: Array[U64]) => None\n"
    "  fun sink_u64(x: U64) => None";
  TEST_COMPILE(src);
  for(auto& fn : *llvm::unwrap(compile->module))
    if(fn.getName().contains("Main$tag_run"))
      for(auto& block : fn)
        if(block.getName().starts_with("while_body"))
          for(auto& inst : block)
            if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
              if(call->getCalledFunction() != nullptr &&
                call->getCalledFunction()->getName() == "ponyint_gc_poll")
                return;
  FAIL() << "expected ponyint_gc_poll in Main.run after literal/lambda capture"
    " sharing parameter name";
}

// Holder trace functions aren't inlined, so a send stays in one block and
// consecutive sends to a parameter whose trace tests the run-time type still
// merge. The argument is the behaviour's own parameter, not a constant object
// whose descriptor test the optimiser could fold away after inlining.
TEST_F(CodegenOptimisationTest, MergedSendsCallTheHolderTrace)
{
  const char* src =
    "class Foo\n"
    "actor Bar\n"
    "actor Sink\n"
    "  be take(x: (Foo val | Bar tag)) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    go(recover val Foo end)\n"
    "  be go(x: (Foo val | Bar tag)) =>\n"
    "    let s = Sink\n"
    "    s.take(x)\n"
    "    s.take(x)";

  opt.release = true;

  TEST_COMPILE(src);
  DO(optimise());

  ASSERT_GT(count_calls_to("pony_send_next"), (size_t)0);

  size_t calls = 0;

  for(auto& fn : *llvm::unwrap(compile->module))
  {
    // go's __send function traces x once more, as the message to go.
    if(fn.isDeclaration() || !fn.getName().contains("Main$tag_go") ||
      fn.getName().ends_with("__send"))
      continue;

    for(auto& block : fn)
    {
      for(auto& inst : block)
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
        if((call == nullptr) || !is_holder_trace(call->getCalledFunction()))
          continue;

        calls++;
        EXPECT_TRUE(call->getCalledFunction()->hasFnAttribute(
          llvm::Attribute::NoInline));
      }
    }
  }

  EXPECT_EQ(calls, 2u);
}

// A send of a value held through tag makes one call to trace it, so
// consecutive sends still merge.
TEST_F(CodegenOptimisationTest, MergedSendsThroughTag)
{
  const char* src =
    "actor Sink\n"
    "  be take(x: Any tag) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    go((U64(1), U8(2)))\n"
    "  be go(x: Any tag) =>\n"
    "    let s = Sink\n"
    "    s.take(x)\n"
    "    s.take(x)";

  opt.release = true;

  TEST_COMPILE(src);
  DO(optimise());

  ASSERT_GT(count_calls_to("pony_send_next"), (size_t)0);

  // go's __send function traces x once more, as the message to go.
  size_t calls = 0;

  for(auto& fn : *llvm::unwrap(compile->module))
  {
    if(fn.isDeclaration() || !fn.getName().contains("Main$tag_go") ||
      fn.getName().ends_with("__send"))
      continue;

    for(auto& block : fn)
    {
      for(auto& inst : block)
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
        if((call == nullptr) || (call->getCalledFunction() == nullptr) ||
          !call->getCalledFunction()->getName().contains("_TraceTag"))
          continue;

        calls++;
        EXPECT_TRUE(call->getCalledFunction()->hasFnAttribute(
          llvm::Attribute::NoInline));
      }
    }
  }

  EXPECT_EQ(calls, 2u);
}


TEST_F(CodegenOptimisationTest, DispatchUsesItsOwnContext)
{
  // The dispatch function has the context as a parameter, so a behaviour that's
  // inlined in it uses that and not the result of pony_ctx.
  const char* src =
    "class Foo\n"
    "  let x: U64\n"
    "  new create(x': U64) => x = x'\n"

    "actor Keeper\n"
    "  var foo: Foo = Foo(0)\n"
    "  be keep(n: U64) => foo = Foo(n)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Keeper.keep(1)";

  opt.release = true;
  TEST_COMPILE(src);
  DO(optimise());

  llvm::Function* dispatch =
    llvm::unwrap(compile->module)->getFunction("Keeper$Dispatch");
  ASSERT_NE(nullptr, dispatch);
  size_t allocations = 0;

  for(auto& block : *dispatch)
  {
    for(auto& inst : block)
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);

      if((call == nullptr) || (call->getCalledFunction() == nullptr))
        continue;

      llvm::StringRef name = call->getCalledFunction()->getName();

      // The pass replaces the uses of a pony_ctx call and leaves the call.
      if(name == "pony_ctx")
        EXPECT_TRUE(call->use_empty());

      if(name.starts_with("pony_alloc_small"))
      {
        allocations++;
        EXPECT_EQ(dispatch->getArg(0), call->getArgOperand(0));
      }
    }
  }

  EXPECT_LT(0u, allocations);
}

#ifdef PLATFORM_IS_X86
TEST_F(CodegenOptimisationTest, CpuidHasSideEffects)
{
  // Time.perf_begin and Time.perf_end run cpuid and don't use its results.
  // LLVM removes the assembly code if it has no side effects.
  const char* src =
    "use @\"internal.x86.cpuid\"[(I32, I32, I32, I32)](eax: I32)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @\"internal.x86.cpuid\"(I32(0))";
  TEST_COMPILE(src);

  auto fun = llvm::unwrap(compile->module)->getFunction("internal.x86.cpuid");
  ASSERT_NE(nullptr, fun);
  llvm::InlineAsm* code = nullptr;

  for(auto& block : *fun)
    for(auto& inst : block)
      if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
        code = llvm::dyn_cast<llvm::InlineAsm>(call->getCalledOperand());

  ASSERT_NE(nullptr, code);
  EXPECT_TRUE(code->hasSideEffects());
}
#endif


TEST_F(CodegenOptimisationTest, PartialConstructorErrorVerifiesLLVMIR)
{
  // Regression for #4475: error-flag returns in partial constructors must
  // produce valid LLVM IR with no instructions after a terminator.
  const char* const cases[] = {
    "class Foo\n"
    "  new create(a: U32) ? =>\n"
    "    error\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try let f = Foo(1)? end\n",

    "class Foo\n"
    "  new create(a: U64) ? =>\n"
    "    if a > 10 then error end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    try let f = Foo(1)? end\n",
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src);
    DO(optimise());
  }
}


TEST_F(CodegenOptimisationTest, HeapToStackEmptyTypedArrayIterator)
{
  // Regression for #4059: HeapToStack optimization on an empty typed array
  // literal's iterator must not crash or produce invalid IR.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: HtmlNode = P\n"
    "    p.apply()\n"
    "class P is HtmlNode\n"
    "  fun apply(): None =>\n"
    "    for f in [as HtmlNode:].values() do\n"
    "      None\n"
    "    end\n"
    "interface HtmlNode\n"
    "  fun apply(): None\n";

  set_builtin(nullptr);
  DO(post_link(src, [](llvm::Module&, Lto) {}, RootCopies::made,
    Modules::all));
}

TEST_F(CodegenOptimisationTest, PollsCacheCurrentActorOnceInEntryBlock)
{
  opt.release = true;
  const char* src =
    "interface Visitor\n"
    "  fun ref step(n: U64, w: Walker): Array[U64]\n"
    "class Deep\n"
    "  fun \\noinline\\ ref step(n: U64, w: Walker): Array[U64] =>\n"
    "    var i: U64 = 0\n"
    "    while i < 4 do i = i + 1 end\n"
    "    Array[U64]\n"
    "    if n > 0 then w.walk(n - 1, this) else Array[U64] end\n"
    "class Loops\n"
    "  fun ref step(n: U64, w: Walker): Array[U64] =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do i = i + 1 end\n"
    "    Array[U64]\n"
    "  fun ref no_poll(): U64 => 1\n"
    "class Flat\n"
    "  fun ref step(n: U64, w: Walker): Array[U64] => Array[U64]\n"
    "class Walker\n"
    "  fun ref walk(n: U64, v: Visitor): Array[U64] =>\n"
    "    Array[U64]\n"
    "    v.step(n, this)\n"
    "actor Main\n"
    "  var out: U64 = 0\n"
    "  new create(env: Env) => work(3)\n"
    "  be work(n: U64) =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do out = out + i; i = i + 1 end\n"
    "    var j: U64 = 0\n"
    "    while j < n do out = out + j; j = j + 1 end\n"
    "    out = out + Loops.no_poll()\n"
    "    let v: Visitor =\n"
    "      if n > 5 then Deep elseif n > 2 then Loops else Flat end\n"
    "    Walker.walk(n, v)\n";

  TEST_COMPILE(src);
  auto* module = llvm::unwrap(compile->module);

  auto check_cached = [](llvm::Function& fn, size_t min_polls,
    bool check_no_synthetic_poll_loc)
  {
    llvm::CallBase* actor_call = nullptr;
    size_t actor_calls = 0;
    size_t poll_calls = 0;
    for(auto& block : fn)
    {
      for(auto& inst : block)
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
        if(call == nullptr || call->getCalledFunction() == nullptr)
          continue;
        llvm::StringRef name = call->getCalledFunction()->getName();
        if(name == "ponyint_gc_actor")
        {
          actor_calls++;
          actor_call = call;
        }
        else if(name == "ponyint_gc_poll")
        {
          poll_calls++;
        }
      }
    }
    EXPECT_EQ(1u, actor_calls) << fn.getName().str();
    EXPECT_GE(poll_calls, min_polls) << fn.getName().str();
    ASSERT_NE(nullptr, actor_call) << fn.getName().str();
    EXPECT_EQ(&fn.getEntryBlock(), actor_call->getParent())
      << fn.getName().str();
    ASSERT_EQ(1u, actor_call->arg_size());
    llvm::Value* ctx = actor_call->getArgOperand(0);
    auto* ctx_call = llvm::dyn_cast<llvm::CallBase>(ctx);
    ASSERT_NE(nullptr, ctx_call) << fn.getName().str();
    ASSERT_NE(nullptr, ctx_call->getCalledFunction());
    EXPECT_EQ("pony_ctx", ctx_call->getCalledFunction()->getName());
    EXPECT_EQ(actor_call, ctx_call->getNextNode()) << fn.getName().str();
    ASSERT_NE(nullptr, fn.getSubprogram()) << fn.getName().str();
    const llvm::DebugLoc& dl = actor_call->getDebugLoc();
    EXPECT_TRUE(bool(dl)) << fn.getName().str();
    if(dl)
    {
      EXPECT_EQ(0u, dl.getLine());
      EXPECT_EQ(fn.getSubprogram(), dl.getScope());
    }
    llvm::SmallVector<llvm::DebugLoc, 4> poll_locs;
    for(auto& block : fn)
    {
      for(auto& inst : block)
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
        if(call == nullptr || call->getCalledFunction() == nullptr ||
          call->getCalledFunction()->getName() != "ponyint_gc_poll")
          continue;
        ASSERT_EQ(3u, call->arg_size());
        EXPECT_EQ(ctx, call->getArgOperand(0)) << fn.getName().str();
        EXPECT_EQ(actor_call, call->getArgOperand(2)) << fn.getName().str();
        poll_locs.push_back(call->getDebugLoc());
      }
    }
    if(check_no_synthetic_poll_loc)
    {
      // The first poll triggers gc_actor() and the second hits the cache;
      // neither may inherit gc_actor's synthetic line-0 entry location.
      ASSERT_GE(poll_locs.size(), 2u) << fn.getName().str();
      for(const llvm::DebugLoc& loc : poll_locs)
        EXPECT_FALSE(bool(loc) && loc.getLine() == 0u) << fn.getName().str();
    }
  };

  llvm::Function* work_be = nullptr;
  llvm::Function* rec_gc = nullptr;
  llvm::Function* tail_dispatch = nullptr;
  llvm::Function* no_poll = nullptr;
  for(auto& fn : *module)
  {
    if(fn.isDeclaration())
      continue;
    llvm::StringRef name = fn.getName();
    if(name.starts_with("Main$tag_work_"))
      work_be = &fn;
    else if(name.starts_with("Deep$ref_step_") && name.ends_with("_.gc"))
      rec_gc = &fn;
    else if(name.find(".gc.tail_dispatch") != llvm::StringRef::npos)
      tail_dispatch = &fn;
    else if(name.starts_with("Loops$ref_no_poll_"))
      no_poll = &fn;
  }

  ASSERT_NE(nullptr, work_be);
  ASSERT_NE(nullptr, rec_gc);
  ASSERT_NE(nullptr, no_poll);
  check_cached(*work_be, 2, true);
  check_cached(*rec_gc, 2, false);
  if(!is_i386(opt.triple))
  {
    ASSERT_NE(nullptr, tail_dispatch);
    EXPECT_TRUE(tail_dispatch->hasFnAttribute(PONY_ATTR_GC_TAIL_DISPATCH));
    EXPECT_EQ(nullptr, tail_dispatch->getSubprogram());
    // An arm of a .gc.tail_dispatch that calls a recursive copy usually doesn't
    // poll. So each poll block calls ponyint_gc_actor, and the entry block
    // doesn't.
    size_t dispatch_actors = 0;
    size_t dispatch_polls = 0;
    for(auto& block : *tail_dispatch)
    {
      for(auto& inst : block)
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
        if(call == nullptr || call->getCalledFunction() == nullptr)
          continue;
        llvm::StringRef name = call->getCalledFunction()->getName();
        if(name == "ponyint_gc_actor")
        {
          dispatch_actors++;
          EXPECT_NE(&tail_dispatch->getEntryBlock(), call->getParent());
          EXPECT_FALSE(bool(call->getDebugLoc()));
        }
        else if(name == "ponyint_gc_poll")
        {
          dispatch_polls++;
          ASSERT_EQ(3u, call->arg_size());
          auto* actor = llvm::dyn_cast<llvm::CallBase>(call->getArgOperand(2));
          ASSERT_NE(nullptr, actor);
          EXPECT_EQ(call->getParent(), actor->getParent());
        }
      }
    }
    EXPECT_EQ(2u, dispatch_polls);
    EXPECT_EQ(dispatch_polls, dispatch_actors);
  }
  EXPECT_EQ(0u, count_calls(*no_poll, "ponyint_gc_actor"));
}

TEST_F(CodegenOptimisationTest, PostLinkHoistsCurrentActorLoadOutOfPolledLoops)
{
  const char* src =
    "use @opaque_step[U64](i: U64)\n"
    "class Helper\n"
    "  fun \\noinline\\ ref work(n: U64): U64 =>\n"
    "    var total: U64 = 0\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      total = total + @opaque_step(i)\n"
    "      i = i + 1\n"
    "    end\n"
    "    total\n"
    "  fun ref inline_work(n: U64): U64 =>\n"
    "    var total: U64 = 0\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      total = total + @opaque_step(i)\n"
    "      i = i + 1\n"
    "    end\n"
    "    total\n"
    "  fun \\noinline\\ ref rec(n: U64, acc: U64): U64 =>\n"
    "    if n == 0 then acc else rec(n - 1, acc + @opaque_step(n)) end\n"
    "actor Main\n"
    "  var out: U64 = 0\n"
    "  new create(env: Env) => run(100)\n"
    "  be run(n: U64) =>\n"
    "    let h = Helper\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      let w = h.work(8)\n"
    "      let iw = h.inline_work(n)\n"
    "      out = out + @opaque_step(i) + w + iw\n"
    "      i = i + 1\n"
    "    end\n"
    "    let r = h.rec(n, 0)\n"
    "    out = out + r\n";

  auto check_loop_uses_hoisted_actor = [](llvm::Function& fn,
    const llvm::DataLayout& dl, size_t min_polled_loops)
  {
    EXPECT_EQ(0u, count_calls(fn, "ponyint_gc_actor")) << fn.getName().str();
    EXPECT_EQ(0u, count_calls(fn, "ponyint_gc_poll")) << fn.getName().str();
    llvm::DominatorTree dom(fn);
    llvm::LoopInfo loops(dom);
    size_t polled_loops = 0;
    size_t heap_tests_checked = 0;
    for(llvm::Loop* loop : loops.getLoopsInPreorder())
    {
      bool has_poll = false;
      for(llvm::BasicBlock* block : loop->blocks())
      {
        if(loops.getLoopFor(block) != loop)
          continue;
        for(llvm::Instruction& inst : *block)
        {
          auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
          if(call != nullptr && call->getCalledFunction() != nullptr &&
            call->getCalledFunction()->getName() == "ponyint_gc_begin_mark")
            has_poll = true;
        }
        auto* br = llvm::dyn_cast<llvm::CondBrInst>(block->getTerminator());
        if(br == nullptr)
          continue;
        auto* cmp = llvm::dyn_cast<llvm::ICmpInst>(br->getCondition());
        if(cmp == nullptr)
          continue;
        const llvm::Value* actor = nullptr;
        bool matched =
          loads_field(cmp->getOperand(0), stand_in_used, &actor, dl) &&
          loads_field(cmp->getOperand(1), stand_in_next, &actor, dl);
        if(!matched)
        {
          actor = nullptr;
          matched =
            loads_field(cmp->getOperand(1), stand_in_used, &actor, dl) &&
            loads_field(cmp->getOperand(0), stand_in_next, &actor, dl);
        }
        if(matched)
        {
          heap_tests_checked++;
          auto* actor_load = llvm::dyn_cast_or_null<llvm::LoadInst>(actor);
          ASSERT_NE(nullptr, actor_load) << fn.getName().str();
          EXPECT_EQ(nullptr, loops.getLoopFor(actor_load->getParent()))
            << "actor load remained inside polled loop in "
            << fn.getName().str();
        }
      }
      if(has_poll)
        polled_loops++;
    }
    EXPECT_GE(polled_loops, min_polled_loops) << fn.getName().str();
    EXPECT_GE(heap_tests_checked, min_polled_loops) << fn.getName().str();
  };

  auto inspect = [&](llvm::Module& module, Lto)
  {
    llvm::Function* run_be = nullptr;
    llvm::Function* work_gc = nullptr;
    llvm::Function* rec_gc = nullptr;
    for(auto& fn : module)
    {
      if(fn.isDeclaration())
        continue;
      llvm::StringRef name = fn.getName();
      if(name.starts_with("Main$tag_run_"))
        run_be = &fn;
      else if(name.starts_with("Helper$ref_work_") && name.ends_with("_.gc"))
        work_gc = &fn;
      else if(name.starts_with("Helper$ref_rec_") && name.ends_with("_.gc"))
        rec_gc = &fn;
    }
    ASSERT_NE(nullptr, run_be);
    ASSERT_NE(nullptr, work_gc);
    ASSERT_NE(nullptr, rec_gc);
    // Main.run has both its own outer loop and the inlined inner loop of
    // Helper.inline_work.
    check_loop_uses_hoisted_actor(*run_be, module.getDataLayout(), 2);
    check_loop_uses_hoisted_actor(*work_gc, module.getDataLayout(), 1);
    check_loop_uses_hoisted_actor(*rec_gc, module.getDataLayout(), 1);
  };

  for(auto linkage : {llvm::GlobalValue::ExternalLinkage,
    llvm::GlobalValue::AvailableExternallyLinkage})
  {
    SCOPED_TRACE(linkage == llvm::GlobalValue::ExternalLinkage ?
      "defined" : "imported");
    auto prepare = [&](llvm::Module& module)
    {
      ASSERT_NO_FATAL_FAILURE(define_stand_in_poll(module));
      auto* actor_fn = module.getFunction("ponyint_gc_actor");
      ASSERT_NE(nullptr, actor_fn);
      actor_fn->setLinkage(linkage);
    };
    DO(post_link(src, inspect, RootCopies::made, Modules::all, prepare));
  }
}

TEST_F(CodegenOptimisationTest, PostLinkUnswitchesHoistedLoopsInThinLTO)
{
  set_builtin(nullptr);
  const char* src =
    "use @pony_exitcode[None](code: I32)\n"
    "class Helper\n"
    "  fun ref inline_sum(n: U64): U64 =>\n"
    "    var s: U64 = 0\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      s = s + (i xor (s >> 3))\n"
    "      i = i + 1\n"
    "    end\n"
    "    s\n"
    "  fun \\noinline\\ ref rec_sum(n: U64, acc: U64) =>\n"
    "    if n == 0 then\n"
    "      @pony_exitcode(acc.i32())\n"
    "    else\n"
    "      rec_sum(n - 1, acc + (n xor (acc >> 3)))\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) => run(env.args.size().u64())\n"
    "  be run(n: U64) =>\n"
    "    let h = Helper\n"
    "    var s: U64 = 0\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      s = s + h.inline_sum(n)\n"
    "      i = i + 1\n"
    "    end\n"
    "    h.rec_sum(n, s)\n";

  auto inspect = [&](llvm::Module& module, Lto)
  {
    llvm::Function* run_be = nullptr;
    llvm::Function* rec_gc = nullptr;
    for(auto& fn : module)
    {
      if(fn.isDeclaration())
        continue;
      llvm::StringRef name = fn.getName();
      if(name.starts_with("Main$tag_run_"))
        run_be = &fn;
      else if(name.starts_with("Helper$ref_rec_sum_") && name.ends_with("_.gc"))
        rec_gc = &fn;
    }
    ASSERT_NE(nullptr, run_be);
    ASSERT_NE(nullptr, rec_gc);
    // LTO unswitches the loop in Main.run; InlineGcActor hoists
    // ponyint_gc_actor out of the TailCallElim loop in Helper.rec_sum_.gc, so
    // ThinLTO unswitches it via UnswitchPolledLoops too.
    EXPECT_EQ(0u, count_calls(*run_be, "ponyint_gc_actor"));
    EXPECT_EQ(0u, count_calls(*rec_gc, "ponyint_gc_actor"));
    {
      llvm::DominatorTree dom(*run_be);
      llvm::LoopInfo info(dom);
      bool has_unswitched = false;
      for(llvm::Loop* loop : info.getLoopsInPreorder())
      {
        PolledLoop facts = polled_loop_facts(loop, info);
        if(!facts.polls() && entered_when_no_collection_is_due(loop,
          stand_in_heap_test, module.getDataLayout()))
          has_unswitched = true;
      }
      EXPECT_TRUE(has_unswitched) << run_be->getName().str();
    }
    {
      EXPECT_FALSE(polled_loop_tag_left(module));
      llvm::DominatorTree dom(*rec_gc);
      llvm::LoopInfo info(dom);
      size_t polling = 0;
      size_t unpolled_copies = 0;
      for(llvm::Loop* loop : info.getLoopsInPreorder())
      {
        PolledLoop facts = polled_loop_facts(loop, info);
        if(facts.polls())
        {
          polling++;
          continue;
        }
        if(!facts.runtime_unroll_disabled)
          continue;
        bool guarded = entered_when_no_collection_is_due(loop,
          stand_in_heap_test, module.getDataLayout());
        if(!guarded)
        {
          // ThinLTO can keep a zero-trip guard block between the heap test and
          // the unpolled loop entry.
          llvm::BasicBlock* pre = loop->getLoopPredecessor();
          llvm::BasicBlock* parent =
            pre == nullptr ? nullptr : pre->getSinglePredecessor();
          if(parent != nullptr)
          {
            auto* br = llvm::dyn_cast<llvm::CondBrInst>(
              parent->getTerminator());
            auto* cmp = br == nullptr ? nullptr :
              llvm::dyn_cast<llvm::ICmpInst>(br->getCondition());
            if(cmp != nullptr)
            {
              llvm::CmpInst::Predicate pred = br->getSuccessor(0) == pre ?
                cmp->getPredicate() : cmp->getInversePredicate();
              guarded = is_no_collection_compare(cmp, pred,
                stand_in_heap_test, module.getDataLayout());
            }
          }
        }
        if(guarded)
          unpolled_copies++;
      }
      EXPECT_EQ(1u, polling) << rec_gc->getName().str();
      EXPECT_EQ(1u, unpolled_copies) << rec_gc->getName().str();
    }
  };

  for(auto linkage : {llvm::GlobalValue::ExternalLinkage,
    llvm::GlobalValue::AvailableExternallyLinkage})
  {
    SCOPED_TRACE(linkage == llvm::GlobalValue::ExternalLinkage ?
      "defined" : "imported");
    auto prepare = [&](llvm::Module& module)
    {
      ASSERT_NO_FATAL_FAILURE(define_stand_in_poll(module));
      auto* actor_fn = module.getFunction("ponyint_gc_actor");
      ASSERT_NE(nullptr, actor_fn);
      actor_fn->setLinkage(linkage);
    };
    DO(post_link(src, inspect, RootCopies::made, Modules::all, prepare));
  }
}

TEST_F(CodegenOptimisationTest, FunTagCalledThroughNonTagReceiversGetsCopy)
{
  const char* src =
    "class C\n"
    "  fun tag churn(n: U64): U64 =>\n"
    "    var total: U64 = 0\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      total = total + i\n"
    "      i = i + 1\n"
    "    end\n"
    "    total\n"
    "primitive P\n"
    "  fun tag churn(n: U64): U64 =>\n"
    "    var total: U64 = 0\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      total = total + i\n"
    "      i = i + 1\n"
    "    end\n"
    "    total\n"
    "actor Main\n"
    "  var _sum: U64 = 0\n"
    "  new create(env: Env) => run(3)\n"
    "  fun tag self_churn(n: U64): U64 =>\n"
    "    var total: U64 = 0\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      total = total + i\n"
    "      i = i + 1\n"
    "    end\n"
    "    total\n"
    "  fun ref wrapper(c: C ref, n: U64): U64 =>\n"
    "    Array[U64]\n"
    "    c.churn(n)\n"
    "  be run(n: U64) =>\n"
    "    let c: C ref = C\n"
    "    let v: C val = recover val C end\n"
    "    let b: C box = c\n"
    "    let t: C tag = c\n"
    "    let r1 = c.churn(n)\n"
    "    let r2 = v.churn(n)\n"
    "    let r3 = b.churn(n)\n"
    "    let r4 = t.churn(n)\n"
    "    let r5 = this.self_churn(n)\n"
    "    let r6 = P.churn(n)\n"
    "    let r7 = wrapper(c, n)\n"
    "    _sum = r1 + r2 + r3 + r4 + r5 + r6 + r7";

  TEST_COMPILE(src);
  EXPECT_TRUE(has_copy("C$tag_churn_"));
  EXPECT_TRUE(has_copy("Main$tag_self_churn_"));
  EXPECT_TRUE(has_copy("P$tag_churn_"));
  EXPECT_TRUE(has_copy("Main$ref_wrapper_"));

  for(auto& fn : *llvm::unwrap(compile->module))
  {
    llvm::StringRef name = fn.getName();
    EXPECT_FALSE(name.contains("C$ref_churn_")) << name.str();
    EXPECT_FALSE(name.contains("C$val_churn_")) << name.str();
    EXPECT_FALSE(name.contains("C$box_churn_")) << name.str();
    EXPECT_FALSE(name.contains("Main$ref_self_churn_")) << name.str();
    EXPECT_FALSE(name.contains("P$val_churn_")) << name.str();
  }

  llvm::Function* run_fn = nullptr;
  for(auto* fn : functions_named("Main$tag_run_", ""))
    if(!fn->getName().ends_with("__send"))
      run_fn = fn;
  ASSERT_NE(nullptr, run_fn);
  size_t c_gc_calls = 0;
  size_t self_gc_calls = 0;
  size_t p_gc_calls = 0;
  size_t wrapper_gc_calls = 0;
  size_t ordinary_calls = 0;
  for(auto& block : *run_fn)
  {
    for(auto& inst : block)
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if(call == nullptr || call->getCalledFunction() == nullptr)
        continue;
      llvm::StringRef name = call->getCalledFunction()->getName();
      if(name.starts_with("C$tag_churn_") && name.ends_with("_.gc"))
        c_gc_calls++;
      else if(name.starts_with("Main$tag_self_churn_") &&
        name.ends_with("_.gc"))
        self_gc_calls++;
      else if(name.starts_with("P$tag_churn_") && name.ends_with("_.gc"))
        p_gc_calls++;
      else if(name.starts_with("Main$ref_wrapper_") && name.ends_with("_.gc"))
        wrapper_gc_calls++;
      else if(name.contains("_churn_") || name.contains("_self_churn_") ||
        name.contains("_wrapper_"))
        ordinary_calls++;
    }
  }
  EXPECT_EQ(4u, c_gc_calls);
  EXPECT_EQ(1u, self_gc_calls);
  EXPECT_EQ(1u, p_gc_calls);
  EXPECT_EQ(1u, wrapper_gc_calls);
  EXPECT_EQ(0u, ordinary_calls);
}

TEST_F(CodegenOptimisationTest, FunTagDirectCallWithOmittedDefaultGetsCopy)
{
  const char* src =
    "interface I\n"
    "  fun tag churn(n: U64 = 4): U64\n"
    "class C is I\n"
    "  fun tag churn(n: U64 = 4): U64 =>\n"
    "    var total: U64 = 0\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      total = total + i\n"
    "      i = i + 1\n"
    "    end\n"
    "    total\n"
    "actor Main\n"
    "  var _sum: U64 = 0\n"
    "  new create(env: Env) => run()\n"
    "  fun ref call_default[T: I ref](x: T): U64 =>\n"
    "    Array[U64]\n"
    "    x.churn()\n"
    "  be run() =>\n"
    "    let c: C ref = C\n"
    "    let r0 = c.churn(2)\n"
    "    let r1 = call_default[C](c)\n"
    "    _sum = r0 + r1";

  TEST_COMPILE(src);
  EXPECT_TRUE(has_copy("C$tag_churn_"));
  EXPECT_TRUE(functions_named("C$ref_churn_", ".gc").empty());
  EXPECT_FALSE(functions_named("C$tag_churn$$d0", "").empty());

  auto callers = functions_named("Main$ref_call_default_", ".gc");
  ASSERT_EQ(1u, callers.size());
  size_t default_calls = 0;
  size_t gc_calls = 0;
  for(auto& block : *callers[0])
  {
    for(auto& inst : block)
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if(call == nullptr || call->getCalledFunction() == nullptr)
        continue;
      llvm::StringRef name = call->getCalledFunction()->getName();
      if(name.contains("churn$$d0"))
        default_calls++;
      else if(name.starts_with("C$tag_churn_") && name.ends_with("_.gc"))
        gc_calls++;
    }
  }
  EXPECT_EQ(1u, default_calls);
  EXPECT_EQ(1u, gc_calls);
}

TEST_F(CodegenOptimisationTest, FunTagReachedThroughInterfaceHasOneFunction)
{
  // No call reaches churn directly on D. For each receiver capability, one call
  // passes the argument and one omits it.
  const char* src =
    "interface I\n"
    "  fun tag churn(n: U64 = 4): U64\n"
    "class D is I\n"
    "  fun tag churn(n: U64 = 4): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n"
    "actor Main\n"
    "  var _sum: U64 = 0\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    let d: D ref = D\n"
    "    let ir: I ref = d\n"
    "    let iv: I val = recover val D end\n"
    "    let ib: I box = ir\n"
    "    let it: I tag = ir\n"
    "    let r1 = ir.churn(n) + iv.churn(n) + ib.churn(n) + it.churn(n)\n"
    "    let r2 = ir.churn() + iv.churn() + ib.churn() + it.churn()\n"
    "    _sum = r1 + r2";

  TEST_COMPILE(src);
  EXPECT_EQ(2u, functions_named("D$tag_churn_", "").size());
  EXPECT_EQ(1u, functions_named("D$tag_churn_", ".gc").size());
  EXPECT_EQ(1u, functions_named("D$tag_churn$$d0", "").size());

  for(const char* cap : {"ref", "val", "box"})
  {
    SCOPED_TRACE(cap);
    std::string method = std::string("D$") + cap + "_churn";
    EXPECT_TRUE(functions_named((method + "_").c_str(), "").empty());
    EXPECT_TRUE(functions_named((method + "$$d0").c_str(), "").empty());
  }
}

TEST_F(CodegenOptimisationTest, FunTagRecursionThroughNonTagReceivers)
{
  if(!llvm::Triple(opt.triple).isArch64Bit())
    GTEST_SKIP() << NO_JUMP;
  const char* src =
    "interface IRec\n"
    "  fun tag irec(n: U64): U64\n"
    "class IOnly is IRec\n"
    "  fun tag irec(n: U64): U64 =>\n"
    "    if n == 0 then return 0 end\n"
    "    Array[U64]\n"
    "    irec(n - 1)\n"
    "interface IRecTail\n"
    "  fun tag tail_rec(other: IRecTail ref, n: U64): U64\n"
    "class ITailOnly is IRecTail\n"
    "  fun tag tail_rec(other: IRecTail ref, n: U64): U64 =>\n"
    "    if n == 0 then return 0 end\n"
    "    Array[U64]\n"
    "    other.tail_rec(other, n - 1)\n"
    "class SelfRef\n"
    "  fun tag rec(other: SelfRef ref, n: U64): U64 =>\n"
    "    if n == 0 then return 0 end\n"
    "    Array[U64]\n"
    "    other.rec(other, n - 1)\n"
    "class Mutual\n"
    "  fun ref a(n: U64): U64 =>\n"
    "    if n == 0 then return 0 end\n"
    "    Array[U64]\n"
    "    b(this, n - 1)\n"
    "  fun tag b(m: Mutual ref, n: U64): U64 =>\n"
    "    if n == 0 then return 0 end\n"
    "    Array[U64]\n"
    "    m.a(n - 1)\n"
    "actor Main\n"
    "  var _sum: U64 = 0\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    let s: SelfRef ref = SelfRef\n"
    "    let r1 = s.rec(s, n)\n"
    "    let m: Mutual ref = Mutual\n"
    "    let r2 = m.a(n)\n"
    "    let i: IRec ref = IOnly\n"
    "    let r3 = i.irec(n)\n"
    "    let to: ITailOnly ref = ITailOnly\n"
    "    let r4 = to.tail_rec(to, n)\n"
    "    _sum = r1 + r2 + r3 + r4";

  opt.release = true;
  TEST_COMPILE(src);
  EXPECT_TRUE(polls_at_entry("SelfRef$tag_rec_"));
  EXPECT_TRUE(polls_at_entry("Mutual$ref_a_"));
  EXPECT_TRUE(polls_at_entry("Mutual$tag_b_"));
  EXPECT_TRUE(polls_at_entry("IOnly$tag_irec_"));
  EXPECT_TRUE(polls_at_entry("ITailOnly$tag_tail_rec_"));
  EXPECT_FALSE(functions_named("IRec$ref_irec_", ".gc.dispatch").empty());
  EXPECT_FALSE(
    functions_named("IRecTail$ref_tail_rec_", ".gc.tail_dispatch").empty());
  EXPECT_TRUE(functions_named("SelfRef$ref_rec_", ".gc").empty());
  EXPECT_TRUE(functions_named("Mutual$ref_b_", ".gc").empty());
  EXPECT_TRUE(functions_named("ITailOnly$ref_tail_rec_", ".gc").empty());

  auto has_gc_jump = [&](const char* fn_prefix, const char* callee_prefix,
    const char* callee_suffix)
  {
    auto fns = functions_named(fn_prefix, ".gc");
    if(fns.size() != 1)
      return false;
    for(auto& block : *fns[0])
    {
      for(auto& inst : block)
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
        if(call == nullptr || call->getCalledFunction() == nullptr)
          continue;
        llvm::StringRef name = call->getCalledFunction()->getName();
        if(name.starts_with(callee_prefix) && name.ends_with(callee_suffix) &&
          call->hasFnAttr(PONY_ATTR_GC_JUMP))
          return true;
      }
    }
    return false;
  };
  EXPECT_TRUE(has_gc_jump("SelfRef$tag_rec_", "SelfRef$tag_rec_", "_.gc"));
  EXPECT_TRUE(has_gc_jump("Mutual$ref_a_", "Mutual$tag_b_", "_.gc"));
  EXPECT_TRUE(has_gc_jump("Mutual$tag_b_", "Mutual$ref_a_", "_.gc"));
  EXPECT_TRUE(has_gc_jump("ITailOnly$tag_tail_rec_",
    "IRecTail$ref_tail_rec_", ".gc.tail_dispatch"));

  auto tail_dispatches =
    functions_named("IRecTail$ref_tail_rec_", ".gc.tail_dispatch");
  ASSERT_EQ(1u, tail_dispatches.size());
  bool found_tail_target = false;
  for(auto& block : *tail_dispatches[0])
  {
    bool calls_target = false;
    bool target_is_tail = false;
    bool block_polls = false;
    for(auto& inst : block)
    {
      if(is_poll(inst))
        block_polls = true;
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if(call == nullptr || call->getCalledFunction() == nullptr)
        continue;
      llvm::StringRef name = call->getCalledFunction()->getName();
      if(name.starts_with("ITailOnly$tag_tail_rec_") && name.ends_with("_.gc"))
      {
        calls_target = true;
        if(auto* ci = llvm::dyn_cast<llvm::CallInst>(call))
          target_is_tail = ci->isTailCall();
      }
    }
    if(calls_target)
    {
      found_tail_target = true;
      EXPECT_TRUE(target_is_tail);
      EXPECT_FALSE(block_polls);
    }
  }
  EXPECT_TRUE(found_tail_target);
}

TEST_F(CodegenOptimisationTest, FunTagThroughInterfaceAndUnionGetsDispatch)
{
  const char* src =
    "interface ITag\n"
    "  fun tag churn(n: U64): U64\n"
    "interface IRef\n"
    "  fun ref churn(n: U64): U64\n"
    "interface IDefault\n"
    "  fun tag churn(n: U64 = 4): U64\n"
    "class C is (ITag & IRef & IDefault)\n"
    "  fun tag churn(n: U64 = 4): U64 =>\n"
    "    var total: U64 = 0\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      total = total + i\n"
    "      i = i + 1\n"
    "    end\n"
    "    total\n"
    "class D is (ITag & IRef & IDefault)\n"
    "  fun tag churn(n: U64 = 4): U64 =>\n"
    "    var total: U64 = 0\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      total = total + i\n"
    "      i = i + 1\n"
    "    end\n"
    "    total\n"
    "class E is IRef\n"
    "  fun box churn(n: U64): U64 =>\n"
    "    var total: U64 = 0\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      total = total + i\n"
    "      i = i + 1\n"
    "    end\n"
    "    total\n"
    "actor Main\n"
    "  var _sum: U64 = 0\n"
    "  new create(env: Env) => run(3)\n"
    "  fun ref wrap(x: ITag ref, n: U64): U64 =>\n"
    "    Array[U64]\n"
    "    x.churn(n)\n"
    "  be run(n: U64) =>\n"
    "    let c: C ref = C\n"
    "    let d: D ref = D\n"
    "    let e: E ref = E\n"
    "    let r0 = c.churn(n)\n"
    "    let ir: ITag ref = if n > 1 then c else d end\n"
    "    let iv: ITag val = recover val C end\n"
    "    let ib: ITag box = ir\n"
    "    let r1 = ir.churn(n)\n"
    "    let r2 = iv.churn(n)\n"
    "    let r3 = ib.churn(n)\n"
    "    let iref: IRef ref = if n > 1 then c else e end\n"
    "    let r4 = iref.churn(n)\n"
    "    let u: (C ref | E ref) = if n > 1 then c else e end\n"
    "    let r5 = u.churn(n)\n"
    "    let id: IDefault ref = if n > 1 then c else d end\n"
    "    let r6 = id.churn()\n"
    "    let r7 = wrap(ir, n)\n"
    "    _sum = r0 + r1 + r2 + r3 + r4 + r5 + r6 + r7";

  TEST_COMPILE(src);
  EXPECT_TRUE(has_copy("C$tag_churn_"));
  EXPECT_TRUE(has_copy("Main$ref_wrap_"));
  EXPECT_TRUE(functions_named("C$ref_churn_", ".gc").empty());
  EXPECT_TRUE(functions_named("C$val_churn_", ".gc").empty());
  EXPECT_TRUE(functions_named("C$box_churn_", ".gc").empty());
  EXPECT_TRUE(functions_named("D$ref_churn_", ".gc").empty());
  EXPECT_TRUE(functions_named("D$val_churn_", ".gc").empty());
  EXPECT_TRUE(functions_named("D$box_churn_", ".gc").empty());

  auto calls_c_tag_gc = [&](llvm::Function* fn)
  {
    for(auto& block : *fn)
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(call->getCalledFunction() != nullptr &&
            call->getCalledFunction()->getName().starts_with("C$tag_churn_") &&
            call->getCalledFunction()->getName().ends_with("_.gc"))
            return true;
    return false;
  };
  auto dispatch_calls_c_tag_gc = [&](const char* dispatch_part)
  {
    auto dispatches = functions_named(dispatch_part, ".gc.dispatch");
    if(dispatches.empty())
      return false;
    for(auto* fn : dispatches)
      if(calls_c_tag_gc(fn))
        return true;
    return false;
  };
  EXPECT_TRUE(dispatch_calls_c_tag_gc("ITag$ref_churn_"));
  EXPECT_TRUE(dispatch_calls_c_tag_gc("ITag$val_churn_"));
  EXPECT_TRUE(dispatch_calls_c_tag_gc("ITag$box_churn_"));
  EXPECT_TRUE(dispatch_calls_c_tag_gc("IRef$ref_churn_"));
  EXPECT_TRUE(dispatch_calls_c_tag_gc("IDefault$ref_churn$$p"));
  auto all_dispatches = functions_named("churn", ".gc.dispatch");
  // ITag ref/val/box, IRef ref, IDefault ref (omitting), and union (C | E) ref.
  EXPECT_EQ(6u, all_dispatches.size());
  for(auto* fn : all_dispatches)
    EXPECT_TRUE(calls_c_tag_gc(fn)) << fn->getName().str();
}

TEST_F(CodegenOptimisationTest, FunTagThroughIntersectionGetsDispatch)
{
  const char* src =
    "interface ITagAny\n"
    "  fun tag work(n: U64): Any val\n"
    "interface IRefU64\n"
    "  fun ref work(n: U64): U64\n"
    "class Impl is (ITagAny & IRefU64)\n"
    "  fun tag work(n: U64): U64 =>\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      Array[U64]\n"
    "      i = i + 1\n"
    "    end\n"
    "    i\n"
    "actor Main\n"
    "  var _sum: U64 = 0\n"
    "  new create(env: Env) => run(3)\n"
    "  be run(n: U64) =>\n"
    "    let imp: Impl ref = Impl\n"
    "    let r0 = imp.work(n)\n"
    "    let ab: (ITagAny ref & IRefU64 ref) = imp\n"
    "    let ab_tag: (ITagAny tag & IRefU64 tag) = imp\n"
    "    let r1 = ab.work(n)\n"
    "    let r2 = ab_tag.work(n)\n"
    "    _sum = r0 + r1 + (match r2 | let u: U64 => u else 0 end)";

  TEST_COMPILE(src);
  EXPECT_TRUE(has_copy("Impl$tag_work_"));
  EXPECT_TRUE(functions_named("Impl$ref_work_", ".gc").empty());
  auto dispatches = functions_named("_work_", ".gc.dispatch");
  EXPECT_EQ(2u, dispatches.size());
  for(auto* fn : dispatches)
  {
    bool calls_impl_gc = false;
    for(auto& block : *fn)
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(call->getCalledFunction() != nullptr &&
            call->getCalledFunction()->getName().starts_with(
              "Impl$tag_work_") &&
            call->getCalledFunction()->getName().ends_with("_.gc"))
            calls_impl_gc = true;
    EXPECT_TRUE(calls_impl_gc) << fn->getName().str();
  }
}

TEST_F(CodegenOptimisationTest, FunTagSmallHelperAndDefaultInTailPosition)
{
  const char* src =
    "trait val THelper\n"
    "  fun tag add_default(x: U64, d: U64 = 1): U64 => x + d\n"
    "primitive Helper is THelper\n"
    "  fun tag add_default(x: U64, d: U64 = 1): U64 => x + d\n"
    "actor Main\n"
    "  var _sum: U64 = 0\n"
    "  new create(env: Env) => run(3)\n"
    "  fun tag inc(x: U64): U64 => x + 1\n"
    "  fun ref sum_acc(n: U64): U64 =>\n"
    "    if n == 0 then\n"
    "      0\n"
    "    else\n"
    "      Array[U64]\n"
    "      this.inc(sum_acc(n - 1))\n"
    "    end\n"
    "  fun ref sum_default[H: THelper val](h: H, n: U64): U64 =>\n"
    "    if n == 0 then\n"
    "      return 0\n"
    "    end\n"
    "    Array[U64]\n"
    "    let r = sum_default[H](h, n - 1)\n"
    "    h.add_default(r)\n"
    "  be run(n: U64) =>\n"
    "    let r1 = sum_acc(n)\n"
    "    let r2 = sum_default[Helper](Helper, n)\n"
    "    _sum = r1 + r2";

  opt.release = true;
  TEST_COMPILE(src);
  // Neither recursive call is in tail position, so each copy has a collecting
  // call and an ordinary one, and checks the stack to choose.
  for(const char* prefix : {"Main$ref_sum_acc_", "Main$ref_sum_default_"})
  {
    SCOPED_TRACE(prefix);
    auto copies = functions_named(prefix, ".gc");
    ASSERT_EQ(1u, copies.size());
    EXPECT_EQ(1u, stack_checks_in(copies[0]));
    EXPECT_EQ(1u, self_calls(copies[0]).size());
  }
}
