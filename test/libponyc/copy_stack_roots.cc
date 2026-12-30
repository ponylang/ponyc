#include <gtest/gtest.h>

#include <functional>
#include <set>
#include <string>
#include <vector>

#include <lto_attributes.h>
#include <lto_metadata.h>

#include "llvm_config_begin.h"
#include <copy_stack_roots.h>
#include <gc_calls.h>
#include <heap_to_stack.h>
#include <ponylto_plugin.h>
#include <llvm/Analysis/AliasAnalysis.h>
#include <llvm/Analysis/CGSCCPassManager.h>
#include <llvm/Analysis/MemorySSA.h>
#include <llvm/Analysis/ModuleSummaryAnalysis.h>
#include <llvm/Analysis/ProfileSummaryInfo.h>
#include <llvm/Analysis/ValueTracking.h>
#include <llvm/AsmParser/Parser.h>
#include <llvm/Bitcode/BitcodeWriter.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Verifier.h>
#include <llvm/LTO/LTO.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Plugins/PassPlugin.h>
#include <llvm/Support/Caching.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/Threading.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Target/TargetMachine.h>
#include <llvm/TargetParser/Host.h>
#include <llvm/Transforms/Utils/AssignGUID.h>
#include "llvm_config_end.h"

namespace
{

// The attributes of src/common/lto_attributes.h, as they appear in IR text.
#define NEVER_RECURSES "\"" PONY_ATTR_NEVER_RECURSES "\""
#define FINISH_ROOTS "\"" PONY_ATTR_GC_FINISH_ROOTS "\""
#define NOALLOC "\"" PONY_ATTR_NOALLOC "\""

// The borrow metadata of src/common/lto_metadata.h, as it appears in IR text.
#define GC_BORROW "!" PONY_MD_GC_BORROW

// A function @f that polls once, with an object %object on the stack in the
// form HeapToStack gives it, and a parameter %heap. Unless with_object replaces
// it, %object is 32 bytes with alignment 16. When the poll returns a context,
// the block %trace runs `trace`, which can use %marking, the context. The
// finishing call @gc_finish_roots takes one root, and @gc_finish_two_roots
// takes two.
class Poll
{
public:
  explicit Poll(std::string trace) : trace_ir(std::move(trace)) {}

  // The alloca of %object, in place of `alloca i8, i64 32, align 16`.
  Poll& with_object(std::string alloca)
  {
    object_ir = std::move(alloca);
    return *this;
  }

  // IR that the entry block runs before the poll.
  Poll& with_entry(std::string ir)
  {
    entry_ir = std::move(ir);
    return *this;
  }

  // IR that goes before @f.
  Poll& with_globals(std::string ir)
  {
    globals_ir = std::move(ir);
    return *this;
  }

  // @f's function attributes, in place of the pony.never_recurses attribute.
  Poll& with_attributes(std::string attributes)
  {
    attributes_text = std::move(attributes);
    return *this;
  }

  std::string ir() const
  {
    return globals_ir + R"(
      declare ptr @ponyint_gc_poll(ptr, ptr, ptr)
      declare void @ponyint_gc_finish(ptr)
      declare void @other(ptr, ptr)
      declare void @collect(ptr)
      declare void @llvm.memcpy.p0.p0.i64(ptr, ptr, i64, i1)
      declare void @llvm.lifetime.start.p0(ptr)
      define private void @gc_finish_roots(ptr %marking,
        ptr captures(none) %root) cold noinline )" FINISH_ROOTS R"( {
        call void @ponyint_gc_finish(ptr %marking)
        ret void
      }
      declare void @gc_finish_two_roots(ptr, ptr captures(none),
        ptr captures(none)) )" FINISH_ROOTS R"(
      define void @f(ptr %ctx, ptr %heap) )" + attributes_text + R"( {
      entry:
        %object = )" + object_ir + R"(
        %frame = alloca { ptr, ptr }, align 8
    )" + entry_ir + R"(
        %marking = call ptr @ponyint_gc_poll(ptr %ctx, ptr null, ptr null)
        %idle = icmp eq ptr %marking, null
        br i1 %idle, label %resume, label %trace
      trace:
    )" + trace_ir + R"(
        br label %resume
      resume:
        ret void
      }
      !0 = !{}
    )";
  }

private:
  std::string trace_ir;
  std::string object_ir = "alloca i8, i64 32, align 16";
  std::string entry_ir;
  std::string globals_ir;
  std::string attributes_text = NEVER_RECURSES;
};

// A borrow of `root` named `name`, as codegen emits it.
static std::string borrow(const std::string& root,
  const std::string& name = "%root")
{
  return name + " = call ptr asm sideeffect \"\", \"=r,0\"(ptr " + root +
    "), " GC_BORROW " !0\n";
}

// Whether a stack slot is a root copy or an ordinary slot.
enum class Slot { root_copy, ordinary };

// The metadata that marks a slot of the kind `slot`, as it appears in IR text.
static std::string slot_metadata(Slot slot)
{
  return slot == Slot::root_copy ?
    std::string(", !") + pony::root_copy_kind + " !0" : "";
}

// Whether `address` points into a root copy that only finishing calls read.
static bool points_into_a_root_copy(const llvm::Value* address)
{
  auto* slot = llvm::dyn_cast<llvm::AllocaInst>(
    llvm::getUnderlyingObject(address));
  return slot != nullptr && pony::isTraceOnlyRootCopy(slot);
}

class CopyStackRootsTest : public testing::Test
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

  // A pass builder and the analysis managers that its pipelines use.
  struct Analyses
  {
    llvm::PassBuilder passes;
    llvm::LoopAnalysisManager loops;
    llvm::FunctionAnalysisManager functions;
    llvm::CGSCCAnalysisManager sccs;
    llvm::ModuleAnalysisManager modules;

    Analyses()
    {
      passes.registerModuleAnalyses(modules);
      passes.registerCGSCCAnalyses(sccs);
      passes.registerFunctionAnalyses(functions);
      passes.registerLoopAnalyses(loops);
      passes.crossRegisterProxies(loops, functions, sccs, modules);
    }
  };

  // Runs `scc_passes` on each SCC of the module, as the CGSCC pipeline does,
  // and checks that the result verifies.
  void run_on_each_scc(llvm::CGSCCPassManager scc_passes)
  {
    Analyses analyses;
    llvm::ModulePassManager module_passes;
    module_passes.addPass(
      llvm::createModuleToPostOrderCGSCCPassAdaptor(std::move(scc_passes)));
    module_passes.run(*module, analyses.modules);
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  }

  // Runs CopyStackRoots on each SCC of the module and checks that the result
  // verifies.
  void run_copy_stack_roots()
  {
    llvm::CGSCCPassManager scc_passes;
    scc_passes.addPass(pony::CopyStackRoots());
    run_on_each_scc(std::move(scc_passes));
  }

  // Parses `ir` and runs CopyStackRoots on it.
  void copy_roots(const std::string& ir)
  {
    ASSERT_NO_FATAL_FAILURE(parse(ir));
    ASSERT_NO_FATAL_FAILURE(run_copy_stack_roots());
  }

  // Parses `ir`, runs HeapToStack on it and checks that the result verifies.
  void heap_to_stack(const std::string& ir)
  {
    ASSERT_NO_FATAL_FAILURE(parse(ir));
    llvm::CGSCCPassManager scc_passes;
    scc_passes.addPass(pony::HeapToStack());
    ASSERT_NO_FATAL_FAILURE(run_on_each_scc(std::move(scc_passes)));
  }

  // The calls in @f, in order, to a function or intrinsic whose name starts
  // with `name`.
  std::vector<llvm::CallInst*> calls_to(const char* name)
  {
    std::vector<llvm::CallInst*> calls;
    for(auto& block : *module->getFunction("f"))
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
          if(call->getCalledFunction() != nullptr &&
            call->getCalledFunction()->getName().starts_with(name))
            calls.push_back(call);
    return calls;
  }

  // The number of borrows in @f of a slot that isn't a root copy.
  size_t object_borrows()
  {
    return borrows_of(Slot::ordinary);
  }

  // The number of borrows in @f of a root copy.
  size_t copy_borrows()
  {
    return borrows_of(Slot::root_copy);
  }

  // The number of borrows in @f whose operand points into a slot of the kind
  // `slot`.
  size_t borrows_of(Slot slot)
  {
    size_t count = 0;
    for(auto& block : *module->getFunction("f"))
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
          if(pony::isGcRootBorrow(*call) &&
            points_into_a_root_copy(call->getArgOperand(0)) ==
              (slot == Slot::root_copy))
            count++;
    return count;
  }

  // Runs ThinLTO at O3, with libponylto's passes, on one module for each IR
  // text in `irs`, and calls `inspect` with each module after optimization. No
  // module reaches code generation. A module without the pony.midbehavior.gc
  // module flag keeps its borrows, because OptimizeGcCalls removes them only
  // from a module with the flag, so `inspect` can count them.
  void thin_lto(std::initializer_list<const char*> irs,
    const std::function<void(const llvm::Module&)>& inspect)
  {
    llvm::InitializeNativeTarget();
    const llvm::Triple triple(llvm::sys::getProcessTriple());
    std::string error;
    const llvm::Target* target = llvm::TargetRegistry::lookupTarget(triple,
      error);
    ASSERT_NE(nullptr, target) << error;
    std::unique_ptr<llvm::TargetMachine> machine(target->createTargetMachine(
      triple, "", "", llvm::TargetOptions(), std::nullopt));
    ASSERT_NE(nullptr, machine);
    // Each module is written as gensplit.cc writes a module for ThinLTO. A
    // MemoryBufferRef refers to its name, so `names` keeps the names.
    std::vector<std::string> names;
    std::vector<std::string> bitcode;
    for(const char* ir : irs)
    {
      ASSERT_NO_FATAL_FAILURE(parse(ir));
      names.push_back("module" + std::to_string(names.size()));
      module->setTargetTriple(triple);
      module->setDataLayout(machine->createDataLayout());
      module->setSourceFileName(names.back());
      llvm::AssignGUIDPass::runOnModule(*module);
      llvm::ProfileSummaryInfo profile(*module);
      llvm::ModuleSummaryIndex index =
        llvm::buildModuleSummaryIndex(*module, nullptr, &profile);
      std::string text;
      llvm::raw_string_ostream out(text);
      llvm::WriteBitcodeToFile(*module, out, false, &index, true);
      bitcode.push_back(text);
    }
    llvm::lto::Config config;
    config.OptLevel = 3;
    config.PostOptModuleHook = [&](unsigned, const llvm::Module& optimized)
    {
      inspect(optimized);
      return false;
    };
    llvm::lto::LTO lto(std::move(config),
      llvm::lto::createInProcessThinBackend(
        llvm::heavyweight_hardware_concurrency(1)));
    for(size_t i = 0; i < bitcode.size(); i++)
    {
      auto input = llvm::lto::InputFile::create(llvm::MemoryBufferRef(
        bitcode[i], names[i]));
      ASSERT_TRUE(bool(input)) << llvm::toString(input.takeError());
      std::vector<llvm::lto::SymbolResolution> resolutions;
      for(const llvm::lto::InputFile::Symbol& symbol : (*input)->symbols())
      {
        llvm::lto::SymbolResolution resolution;
        resolution.Prevailing = !symbol.isUndefined();
        resolution.VisibleToRegularObj = true;
        resolutions.push_back(resolution);
      }
      llvm::Error added = lto.add(std::move(*input), resolutions);
      ASSERT_FALSE(bool(added)) << llvm::toString(std::move(added));
    }
    llvm::Error ran = lto.run([](unsigned, const llvm::Twine&)
      -> llvm::Expected<std::unique_ptr<llvm::CachedFileStream>>
      {
        return std::make_unique<llvm::CachedFileStream>(
          std::make_unique<llvm::raw_null_ostream>());
      });
    ASSERT_FALSE(bool(ran)) << llvm::toString(std::move(ran));
  }

  // The root copy that `finish` receives as its argument `arg` through a
  // borrow, or null.
  static llvm::AllocaInst* copy_through_borrow(llvm::CallInst* finish,
    unsigned arg = 1)
  {
    auto* borrow = llvm::dyn_cast<llvm::CallInst>(finish->getArgOperand(arg));
    if(borrow == nullptr || !pony::isGcRootBorrow(*borrow))
      return nullptr;
    return llvm::dyn_cast<llvm::AllocaInst>(borrow->getArgOperand(0));
  }

  // Checks that from `first` up to the finishing call `finish`, the block has
  // only lifetime starts, memcpys and borrows of root copies.
  static void expect_only_copy_instructions(llvm::Instruction* first,
    llvm::CallInst* finish)
  {
    ASSERT_EQ(finish->getParent(), first->getParent());
    llvm::Instruction* inst = first;
    for(; inst != nullptr && inst != finish; inst = inst->getNextNode())
    {
      auto* call = llvm::dyn_cast<llvm::CallInst>(inst);
      ASSERT_NE(nullptr, call);
      auto* start = llvm::dyn_cast<llvm::LifetimeIntrinsic>(call);
      EXPECT_TRUE(llvm::isa<llvm::MemCpyInst>(call) ||
        (start != nullptr &&
          start->getIntrinsicID() == llvm::Intrinsic::lifetime_start) ||
        (pony::isGcRootBorrow(*call) &&
          points_into_a_root_copy(call->getArgOperand(0))));
    }
    EXPECT_EQ(finish, inst);
  }
};

TEST_F(CopyStackRootsTest, CopiesAStackRootImmediatelyBeforeTheFinishingCall)
{
  ASSERT_NO_FATAL_FAILURE(copy_roots(Poll(borrow("%object") +
    "call void @gc_finish_roots(ptr %marking, ptr %root)\n").ir()));
  EXPECT_EQ(0u, object_borrows());
  EXPECT_EQ(1u, copy_borrows());
  auto finishes = calls_to("gc_finish_roots");
  ASSERT_EQ(1u, finishes.size());
  llvm::CallInst* finish = finishes[0];

  // The root copy is a 32-byte slot in the entry block with the object's
  // alignment. The finishing call receives it through a borrow.
  llvm::AllocaInst* copy = copy_through_borrow(finish);
  ASSERT_NE(nullptr, copy);
  EXPECT_TRUE(pony::isTraceOnlyRootCopy(copy));
  EXPECT_EQ(&module->getFunction("f")->getEntryBlock(), copy->getParent());
  EXPECT_TRUE(copy->isStaticAlloca());
  EXPECT_EQ(32u, copy->getAllocationSize(module->getDataLayout())
    ->getFixedValue());
  EXPECT_FALSE(copy->isArrayAllocation());
  EXPECT_EQ(16u, copy->getAlign().value());

  // In the trace block: the root copy's lifetime starts, a memcpy copies the
  // object into it, a borrow takes the root copy, the finishing call receives
  // the borrow, and the root copy's lifetime ends.
  llvm::Instruction* borrow = finish->getPrevNode();
  ASSERT_EQ(finish->getArgOperand(1), borrow);
  auto* memcpy = llvm::dyn_cast_or_null<llvm::MemCpyInst>(
    borrow->getPrevNode());
  ASSERT_NE(nullptr, memcpy);
  auto* start = llvm::dyn_cast_or_null<llvm::LifetimeIntrinsic>(
    memcpy->getPrevNode());
  ASSERT_NE(nullptr, start);
  EXPECT_EQ(llvm::Intrinsic::lifetime_start, start->getIntrinsicID());
  EXPECT_EQ(copy, start->getArgOperand(0));
  EXPECT_EQ(copy, memcpy->getRawDest());
  auto* source = llvm::dyn_cast<llvm::AllocaInst>(memcpy->getRawSource());
  ASSERT_NE(nullptr, source);
  EXPECT_EQ("object", source->getName());
  EXPECT_EQ(16u, memcpy->getDestAlign().valueOrOne().value());
  EXPECT_EQ(16u, memcpy->getSourceAlign().valueOrOne().value());
  auto* length = llvm::dyn_cast<llvm::ConstantInt>(memcpy->getLength());
  ASSERT_NE(nullptr, length);
  EXPECT_EQ(32u, length->getZExtValue());
  auto* end = llvm::dyn_cast_or_null<llvm::LifetimeIntrinsic>(
    finish->getNextNode());
  ASSERT_NE(nullptr, end);
  EXPECT_EQ(llvm::Intrinsic::lifetime_end, end->getIntrinsicID());
  EXPECT_EQ(copy, end->getArgOperand(0));
}

TEST_F(CopyStackRootsTest, CopiesEachRootOfAFinishingCallWithTwoRoots)
{
  ASSERT_NO_FATAL_FAILURE(copy_roots(R"(
    declare ptr @ponyint_gc_poll(ptr, ptr, ptr)
    declare void @ponyint_gc_finish(ptr)
    define private void @gc_finish_roots(ptr %marking,
      ptr captures(none) %a, ptr captures(none) %b)
      cold noinline )" FINISH_ROOTS R"( {
      call void @ponyint_gc_finish(ptr %marking)
      ret void
    }
    define void @f(ptr %ctx) )" NEVER_RECURSES R"( {
    entry:
      %first = alloca i8, i64 32, align 8
      %second = alloca i8, i64 32, align 8
      %marking = call ptr @ponyint_gc_poll(ptr %ctx, ptr null, ptr null)
      %idle = icmp eq ptr %marking, null
      br i1 %idle, label %resume, label %trace
    trace:
      %a = call ptr asm sideeffect "", "=r,0"(ptr %first),
        )" GC_BORROW R"( !0
      %b = call ptr asm sideeffect "", "=r,0"(ptr %second),
        )" GC_BORROW R"( !0
      %n = load i64, ptr %first
      call void @gc_finish_roots(ptr %marking, ptr %a, ptr %b)
      br label %resume
    resume:
      ret void
    }
    !0 = !{}
  )"));
  EXPECT_EQ(0u, object_borrows());
  EXPECT_EQ(2u, copy_borrows());
  auto finishes = calls_to("gc_finish_roots");
  ASSERT_EQ(1u, finishes.size());
  llvm::CallInst* finish = finishes[0];

  // Each root argument is a borrow of its own root copy, which has the
  // alignment of its object, and a memcpy fills each root copy from that root's
  // object.
  const char* const objects[] = {"first", "second"};
  llvm::AllocaInst* copies[2];
  for(unsigned i = 0; i < 2; i++)
  {
    copies[i] = copy_through_borrow(finish, i + 1);
    ASSERT_NE(nullptr, copies[i]);
    EXPECT_TRUE(pony::isTraceOnlyRootCopy(copies[i]));
    EXPECT_EQ(8u, copies[i]->getAlign().value());
  }
  EXPECT_NE(copies[0], copies[1]);
  auto memcpys = calls_to("llvm.memcpy");
  ASSERT_EQ(2u, memcpys.size());
  for(unsigned i = 0; i < 2; i++)
  {
    SCOPED_TRACE(objects[i]);
    size_t fills = 0;
    for(llvm::CallInst* call : memcpys)
    {
      auto* memcpy = llvm::cast<llvm::MemCpyInst>(call);
      if(memcpy->getRawDest() != copies[i])
        continue;
      EXPECT_EQ(objects[i], memcpy->getRawSource()->getName());
      EXPECT_EQ(8u, memcpy->getDestAlign().valueOrOne().value());
      EXPECT_EQ(8u, memcpy->getSourceAlign().valueOrOne().value());
      fills++;
    }
    EXPECT_EQ(1u, fills);
  }

  // From the first memcpy to the finishing call, the trace block has only
  // lifetime starts, memcpys and borrows of root copies. The load of %first
  // comes before them.
  ASSERT_NO_FATAL_FAILURE(expect_only_copy_instructions(memcpys[0], finish));

  // Both root copies' lifetimes end right after the call.
  std::set<llvm::Value*> ended;
  llvm::Instruction* next = finish->getNextNode();
  for(unsigned i = 0; i < 2; i++)
  {
    auto* end = llvm::dyn_cast_or_null<llvm::LifetimeIntrinsic>(next);
    ASSERT_NE(nullptr, end);
    EXPECT_EQ(llvm::Intrinsic::lifetime_end, end->getIntrinsicID());
    ended.insert(end->getArgOperand(0));
    next = next->getNextNode();
  }
  EXPECT_EQ((std::set<llvm::Value*>{copies[0], copies[1]}), ended);
}

TEST_F(CopyStackRootsTest, CopiesOneRootOfAFinishingCallAndKeepsTheOther)
{
  // %second's borrow also goes into a frame record, so %second keeps its
  // borrow, though the same finishing call receives %object's root copy.
  ASSERT_NO_FATAL_FAILURE(copy_roots(Poll(borrow("%object", "%a") +
    borrow("%second", "%b") +
    "call void @gc_finish_two_roots(ptr %marking, ptr %a, ptr %b)\n"
    "store ptr %b, ptr %frame\n"
    "call void @collect(ptr %frame)\n")
    .with_entry("%second = alloca i8, i64 32, align 8\n").ir()));
  EXPECT_EQ(1u, object_borrows());
  EXPECT_EQ(1u, copy_borrows());
  auto finishes = calls_to("gc_finish_two_roots");
  ASSERT_EQ(1u, finishes.size());
  llvm::CallInst* finish = finishes[0];
  llvm::AllocaInst* copy = copy_through_borrow(finish, 1);
  ASSERT_NE(nullptr, copy);
  EXPECT_TRUE(pony::isTraceOnlyRootCopy(copy));
  auto* kept = llvm::dyn_cast<llvm::CallInst>(finish->getArgOperand(2));
  ASSERT_NE(nullptr, kept);
  EXPECT_TRUE(pony::isGcRootBorrow(*kept));
  EXPECT_EQ("second", kept->getArgOperand(0)->getName());
  auto memcpys = calls_to("llvm.memcpy");
  ASSERT_EQ(1u, memcpys.size());
  auto* memcpy = llvm::cast<llvm::MemCpyInst>(memcpys[0]);
  EXPECT_EQ(copy, memcpy->getRawDest());
  EXPECT_EQ("object", memcpy->getRawSource()->getName());

  // The pass puts only copy instructions between the root copy's memcpy and
  // the call, so %second's borrow is not between them.
  ASSERT_NO_FATAL_FAILURE(expect_only_copy_instructions(memcpy, finish));
}

TEST_F(CopyStackRootsTest, CopiesTheWholeSlotOfAStackRoot)
{
  // HeapToStack gives an object a slot with an array count: a size class up to
  // 512 bytes, and the exact size above that. InstCombine can turn the count
  // into an array type. Each object stores a pointer in its last 8 bytes,
  // beyond the first 32. The root copy and its memcpy cover the whole slot, so
  // the copy holds that pointer.
  struct Case
  {
    const char* object;
    uint64_t bytes;
    uint64_t align;
  };
  const Case cases[] = {
    {"alloca i8, i64 64, align 8", 64, 8},
    {"alloca i8, i64 600, align 8", 600, 8},
    {"alloca [128 x i8], align 16", 128, 16}};
  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.object);
    ASSERT_NO_FATAL_FAILURE(copy_roots(Poll(
      "%last = getelementptr i8, ptr %object, i64 " +
      std::to_string(c.bytes - 8) + "\n"
      "store ptr %heap, ptr %last\n" + borrow("%object") +
      "call void @gc_finish_roots(ptr %marking, ptr %root)\n")
      .with_object(c.object).ir()));
    const llvm::DataLayout& layout = module->getDataLayout();
    auto finishes = calls_to("gc_finish_roots");
    ASSERT_EQ(1u, finishes.size());
    llvm::AllocaInst* copy = copy_through_borrow(finishes[0]);
    ASSERT_NE(nullptr, copy);
    EXPECT_EQ(c.bytes, copy->getAllocationSize(layout)->getFixedValue());
    EXPECT_EQ(c.align, copy->getAlign().value());
    auto memcpys = calls_to("llvm.memcpy");
    ASSERT_EQ(1u, memcpys.size());
    auto* memcpy = llvm::cast<llvm::MemCpyInst>(memcpys[0]);
    EXPECT_EQ(copy, memcpy->getRawDest());
    auto* object = llvm::dyn_cast<llvm::AllocaInst>(memcpy->getRawSource());
    ASSERT_NE(nullptr, object);
    EXPECT_EQ("object", object->getName());
    EXPECT_EQ(c.bytes, object->getAllocationSize(layout)->getFixedValue());
    auto* length = llvm::dyn_cast<llvm::ConstantInt>(memcpy->getLength());
    ASSERT_NE(nullptr, length);
    EXPECT_EQ(c.bytes, length->getZExtValue());
    EXPECT_EQ(c.align, memcpy->getDestAlign().valueOrOne().value());
    EXPECT_EQ(c.align, memcpy->getSourceAlign().valueOrOne().value());
  }
}

TEST_F(CopyStackRootsTest, CopiesOnlyAStackObjectThatOnlyFinishingCallsReceive)
{
  const std::string finish =
    "call void @gc_finish_roots(ptr %marking, ptr %root)\n";
  // A use of %object other than its borrow, before a borrow that a finishing
  // call receives.
  auto beside = [&](const std::string& use)
  {
    return use + borrow("%object") + finish;
  };
  struct Case
  {
    const char* name;
    std::string trace;
    size_t copies;
    size_t borrows = 1;
  };
  const Case cases[] = {
    {"stack object", borrow("%object") + finish, 1},
    {"stack object that two finishing calls receive",
      borrow("%object") + finish + finish, 2},
    {"stack object with two borrows, each for its own finishing call",
      borrow("%object", "%first") +
      "call void @gc_finish_roots(ptr %marking, ptr %first)\n" +
      borrow("%object", "%second") +
      "call void @gc_finish_roots(ptr %marking, ptr %second)\n", 2},
    // The row expects one root copy for each argument of the finishing call.
    {"stack object with two borrows, both for one finishing call",
      borrow("%object", "%first") + borrow("%object", "%second") +
      "call void @gc_finish_two_roots(ptr %marking, ptr %first, ptr %second)\n",
      2},
    {"heap object", borrow("%heap") + finish, 0},
    // The runtime reads a frame record while the call that receives it runs.
    {"stack object in a frame record",
      borrow("%object") +
      "%slot = getelementptr { ptr, ptr }, ptr %frame, i32 0, i32 1\n"
      "store ptr %root, ptr %slot\n"
      "call void @collect(ptr %frame)\n", 0},
    {"stack object that a finishing call and a frame record receive",
      borrow("%object") + finish +
      "store ptr %root, ptr %frame\n"
      "call void @collect(ptr %frame)\n", 0},
    {"stack object passed to a function that doesn't finish a collection",
      borrow("%object") + "call void @other(ptr %marking, ptr %root)\n", 0},
    {"stack object passed as a finishing call's context",
      borrow("%object") +
      "call void @gc_finish_roots(ptr %root, ptr %root)\n", 0},
    {"stack object in a slot outside the entry block",
      "%late = alloca i8, i64 32, align 8\n" + borrow("%late") + finish, 0},
    {"stack object whose borrow has no use", borrow("%object"), 0},
    // Each other use of the object leaves it in memory, unless it is a load, a
    // store into the object or a lifetime marker, directly or through a
    // constant-index GEP.
    {"stack object that a load reads",
      beside("%read = load i64, ptr %object\n"), 1},
    {"stack object that a store writes",
      beside("store volatile i64 1, ptr %object\n"), 1},
    {"stack object that a load reads through a constant-index GEP",
      beside("%field = getelementptr i8, ptr %object, i64 8\n"
        "%read = load i64, ptr %field\n"), 1},
    {"stack object with a lifetime marker",
      beside("call void @llvm.lifetime.start.p0(ptr %object)\n"), 1},
    {"stack object passed to a call",
      beside("call void @other(ptr %ctx, ptr %object)\n"), 0},
    {"stack object whose address is stored",
      beside("store ptr %object, ptr %frame\n"), 0},
    {"stack object whose field's address is stored",
      beside("%field = getelementptr i8, ptr %object, i64 8\n"
        "store ptr %field, ptr %frame\n"), 0},
    {"stack object that a load reads through a variable GEP",
      beside("%index = ptrtoint ptr %heap to i64\n"
        "%field = getelementptr i8, ptr %object, i64 %index\n"
        "%read = load i64, ptr %field\n"), 0},
    {"stack object that a phi passes to a load",
      beside("%either = phi ptr [ %object, %entry ]\n"
        "%read = load i64, ptr %either\n"), 0},
    {"stack object that a select passes to a load",
      beside("%either = select i1 true, ptr %object, ptr %heap\n"
        "%read = load i64, ptr %either\n"), 0},
    {"stack object that a memcpy reads",
      beside("call void @llvm.memcpy.p0.p0.i64(ptr %heap, ptr %object, i64 32,"
        " i1 false)\n"), 0},
    {"stack object that a memcpy writes",
      beside("call void @llvm.memcpy.p0.p0.i64(ptr %object, ptr %heap, i64 32,"
        " i1 false)\n"), 0},
    {"stack object whose field a finishing call receives through a borrow",
      beside("%field = getelementptr i8, ptr %object, i64 8\n" +
        borrow("%field", "%held") +
        "call void @gc_finish_roots(ptr %marking, ptr %held)\n"), 0, 2},
    // One borrow only passes the object as a root. A second borrow, stored into
    // a frame record, keeps the object in memory.
    {"stack object with a root borrow and a frame record borrow",
      beside(borrow("%object", "%held") +
        "store ptr %held, ptr %frame\n"
        "call void @collect(ptr %frame)\n"), 0, 2}};
  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    ASSERT_NO_FATAL_FAILURE(copy_roots(Poll(c.trace).ir()));
    size_t memcpys = 0;
    for(llvm::CallInst* call : calls_to("llvm.memcpy"))
      memcpys += points_into_a_root_copy(
        llvm::cast<llvm::MemCpyInst>(call)->getRawDest()) ? 1 : 0;
    EXPECT_EQ(c.copies, memcpys);
    EXPECT_EQ(c.copies == 0 ? c.borrows : 0u, object_borrows());
    EXPECT_EQ(c.copies, copy_borrows());
    size_t copies = 0;
    for(auto& inst : module->getFunction("f")->getEntryBlock())
      if(auto* slot = llvm::dyn_cast<llvm::AllocaInst>(&inst))
        copies += pony::isTraceOnlyRootCopy(slot) ? 1 : 0;
    EXPECT_EQ(c.copies, copies);
  }
}

TEST_F(CopyStackRootsTest, CopiesAStackRootWhenTheContextIsAPhi)
{
  // After link-time inlining, two polls can share one trace block, which takes
  // the context from a phi.
  ASSERT_NO_FATAL_FAILURE(copy_roots(R"(
    declare ptr @ponyint_gc_poll(ptr, ptr, ptr)
    declare void @ponyint_gc_finish(ptr)
    define private void @gc_finish_roots.1(ptr %marking,
      ptr captures(none) %root) cold noinline )" FINISH_ROOTS R"( {
      call void @ponyint_gc_finish(ptr %marking)
      ret void
    }
    define void @f(ptr %ctx, i1 %c) )" NEVER_RECURSES R"( {
    entry:
      %object = alloca i8, i64 32, align 8
      br i1 %c, label %first, label %second
    first:
      %a = call ptr @ponyint_gc_poll(ptr %ctx, ptr null, ptr null)
      %a.idle = icmp eq ptr %a, null
      br i1 %a.idle, label %resume, label %trace
    second:
      %b = call ptr @ponyint_gc_poll(ptr %ctx, ptr null, ptr null)
      %b.idle = icmp eq ptr %b, null
      br i1 %b.idle, label %resume, label %trace
    trace:
      %marking = phi ptr [ %a, %first ], [ %b, %second ]
      %root = call ptr asm sideeffect "", "=r,0"(ptr %object),
        )" GC_BORROW R"( !0
      call void @gc_finish_roots.1(ptr %marking, ptr %root)
      br label %resume
    resume:
      ret void
    }
    !0 = !{}
  )"));
  EXPECT_EQ(0u, object_borrows());
  auto finishes = calls_to("gc_finish_roots");
  ASSERT_EQ(1u, finishes.size());
  llvm::AllocaInst* copy = copy_through_borrow(finishes[0]);
  ASSERT_NE(nullptr, copy);
  EXPECT_TRUE(pony::isTraceOnlyRootCopy(copy));
  EXPECT_EQ(1u, calls_to("llvm.memcpy").size());
}

TEST_F(CopyStackRootsTest, CopiesOnlyInAFunctionMarkedNeverRecurses)
{
  // A collecting copy has no mark, nor does a clone that LLVM makes of one.
  struct Case
  {
    const char* name;
    std::string attributes;
    size_t copies;
  };
  const Case cases[] = {
    {"function with the mark", NEVER_RECURSES, 1},
    {"function without the mark, such as a clone of a collecting copy", "", 0},
    {"function with another pony attribute", NOALLOC, 0}};
  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    ASSERT_NO_FATAL_FAILURE(copy_roots(Poll(borrow("%object") +
      "call void @gc_finish_roots(ptr %marking, ptr %root)\n")
      .with_attributes(c.attributes).ir()));
    EXPECT_EQ(c.copies, calls_to("llvm.memcpy").size());
    EXPECT_EQ(c.copies == 0 ? 1u : 0u, object_borrows());
    EXPECT_EQ(c.copies, copy_borrows());
  }
}

TEST_F(CopyStackRootsTest, SkipsAMarkedFunctionThatCanRecurse)
{
  // The pass also skips a function that LLVM's call graph shows can call
  // itself, even one with the mark. In the last case, @f and @g each have the
  // mark and a root of their own, so the test counts a memcpy in either
  // function.
  const std::string returns =
    "define void @g(ptr %ctx, ptr %heap) {\n  ret void\n}\n";
  const std::string marked_g_calls_f = R"(
    define void @g(ptr %ctx, ptr %heap) )" NEVER_RECURSES R"( {
    entry:
      %object = alloca i8, i64 32, align 8
      call void @f(ptr %ctx, ptr %heap)
      %marking = call ptr @ponyint_gc_poll(ptr %ctx, ptr null, ptr null)
      %idle = icmp eq ptr %marking, null
      br i1 %idle, label %resume, label %trace
    trace:
      %root = call ptr asm sideeffect "", "=r,0"(ptr %object),
        )" GC_BORROW R"( !0
      call void @gc_finish_roots(ptr %marking, ptr %root)
      br label %resume
    resume:
      ret void
    }
  )";
  const std::string call_g = "call void @g(ptr %ctx, ptr %heap)\n";
  struct Case
  {
    const char* name;
    std::string entry;
    std::string globals;
    size_t copies;
  };
  const Case cases[] = {
    {"function that calls a function that returns", call_g, returns, 1},
    {"function that calls itself", "call void @f(ptr %ctx, ptr %heap)\n", "",
      0},
    {"function that calls a function that calls it", call_g, marked_g_calls_f,
      0}};
  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    ASSERT_NO_FATAL_FAILURE(copy_roots(Poll(borrow("%object") +
      "call void @gc_finish_roots(ptr %marking, ptr %root)\n")
      .with_entry(c.entry).with_globals(c.globals).ir()));
    size_t copies = 0;
    for(auto& fn : *module)
      for(auto& block : fn)
        for(auto& inst : block)
          copies += llvm::isa<llvm::MemCpyInst>(inst) ? 1 : 0;
    EXPECT_EQ(c.copies, copies);
    EXPECT_EQ(c.copies == 0 ? 1u : 0u, object_borrows());
    EXPECT_EQ(c.copies, copy_borrows());
  }
}

TEST_F(CopyStackRootsTest, FindsAFinishingCallByItsAttribute)
{
  // The first declaration has the form in which ThinLTO imports a
  // gc_finish_roots that another module calls: renamed, with the function's
  // attributes. A poll with no roots calls the runtime's ponyint_gc_finish,
  // which receives no roots.
  ASSERT_NO_FATAL_FAILURE(parse(R"(
    declare hidden void @gc_finish_roots.llvm.0(ptr, ptr captures(none)) #0
    declare void @gc_finish_roots(ptr, ptr)
    declare void @ponyint_gc_finish(ptr)
    declare void @other(ptr, ptr) #1
    attributes #0 = { cold noinline )" FINISH_ROOTS R"( }
    attributes #1 = { )" NEVER_RECURSES R"( }
  )"));
  EXPECT_TRUE(pony::isGcFinishRoots(
    module->getFunction("gc_finish_roots.llvm.0")));
  EXPECT_FALSE(pony::isGcFinishRoots(module->getFunction("gc_finish_roots")));
  EXPECT_FALSE(pony::isGcFinishRoots(module->getFunction("ponyint_gc_finish")));
  EXPECT_FALSE(pony::isGcFinishRoots(module->getFunction("other")));
  EXPECT_FALSE(pony::isGcFinishRoots(nullptr));
}

// A module that defines @poll, which polls with a 32-byte stack object %object
// as its root, and the private gc_finish_roots that @poll calls, which traces
// the root.
static const char* const poll_module = R"(
  declare ptr @ponyint_gc_poll(ptr, ptr, ptr)
  declare void @ponyint_gc_finish(ptr)
  declare void @trace(ptr, ptr)
  define private void @gc_finish_roots(ptr %marking,
    ptr captures(none) %root) cold noinline )" FINISH_ROOTS R"( {
    call void @trace(ptr %marking, ptr %root)
    call void @ponyint_gc_finish(ptr %marking)
    ret void
  }
  define void @poll(ptr %ctx) {
  entry:
    %object = alloca [32 x i8], align 8
    %marking = call ptr @ponyint_gc_poll(ptr %ctx, ptr null, ptr null)
    %idle = icmp eq ptr %marking, null
    br i1 %idle, label %resume, label %trace
  trace:
    %root = call ptr asm sideeffect "", "=r,0"(ptr %object),
        )" GC_BORROW R"( !0
    call void @gc_finish_roots(ptr %marking, ptr %root)
    br label %resume
  resume:
    ret void
  }
  !0 = !{}
)";

// A module whose handler @handler, which has the pony.never_recurses attribute,
// calls @poll from poll_module.
static const char* const handler_module = R"(
  declare void @poll(ptr)
  define void @handler(ptr %ctx) )" NEVER_RECURSES R"( {
    call void @poll(ptr %ctx)
    ret void
  }
)";

TEST_F(CopyStackRootsTest, CopiesARootOfAPollInlinedFromAnotherModuleByThinLTO)
{
  // ThinLTO imports @poll into the handler's module and inlines it there.
  // @poll's gc_finish_roots stays in its own module, because it is noinline, so
  // the handler's module calls only a declaration of it.
  bool found = false;
  size_t finishes = 0;
  size_t copied = 0;
  ASSERT_NO_FATAL_FAILURE(thin_lto({poll_module, handler_module},
    [&](const llvm::Module& optimized)
    {
      const llvm::Function* handler = optimized.getFunction("handler");
      if(handler == nullptr || handler->isDeclaration())
        return;
      found = true;
      for(auto& block : *handler)
        for(auto& inst : block)
        {
          auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
          const llvm::Function* callee =
            call == nullptr ? nullptr : call->getCalledFunction();
          if(callee == nullptr || !callee->isDeclaration() ||
            !callee->getName().starts_with("gc_finish_roots.llvm."))
            continue;
          finishes++;
          auto* borrow = llvm::dyn_cast<llvm::CallInst>(call->getArgOperand(1));
          if(borrow != nullptr && pony::isGcRootBorrow(*borrow) &&
            points_into_a_root_copy(borrow->getArgOperand(0)))
            copied++;
        }
    }));
  ASSERT_TRUE(found);
  EXPECT_LT(0u, finishes);
  EXPECT_EQ(finishes, copied);
}

TEST_F(CopyStackRootsTest, MakesNoRootCopyInARecursionThroughAnotherModule)
{
  // @rec calls @back in another module, which calls @rec. ThinLTO doesn't
  // import @back, which is noinline, so @rec's module has no call graph edge
  // back to @rec. @rec has no mark, as a collecting copy has none, so it gets
  // no root copy. With the mark, it gets one, so only the mark keeps the pass
  // out of this recursion.
  auto rec_module = [](const char* attributes)
  {
    return std::string(R"(
    declare ptr @ponyint_gc_poll(ptr, ptr, ptr)
    declare void @ponyint_gc_finish(ptr)
    declare void @back(ptr)
    declare void @trace(ptr, ptr)
    define private void @gc_finish_roots(ptr %marking,
      ptr captures(none) %root) cold noinline )" FINISH_ROOTS R"( {
      call void @trace(ptr %marking, ptr %root)
      call void @ponyint_gc_finish(ptr %marking)
      ret void
    }
    define void @rec(ptr %ctx) )") + attributes + R"( {
    entry:
      %object = alloca [32 x i8], align 8
      %marking = call ptr @ponyint_gc_poll(ptr %ctx, ptr null, ptr null)
      %idle = icmp eq ptr %marking, null
      br i1 %idle, label %resume, label %trace
    trace:
      %root = call ptr asm sideeffect "", "=r,0"(ptr %object),
        )" GC_BORROW R"( !0
      call void @gc_finish_roots(ptr %marking, ptr %root)
      br label %resume
    resume:
      call void @back(ptr %ctx)
      ret void
    }
    !0 = !{}
  )";
  };
  const char* back_module = R"(
    declare void @rec(ptr)
    define void @back(ptr %ctx) noinline {
      call void @rec(ptr %ctx)
      ret void
    }
  )";
  struct Case
  {
    const char* name;
    const char* attributes;
    size_t borrows_kept;
    size_t borrows_copied;
  };
  const Case cases[] = {
    {"without the mark", "", 1, 0},
    {"with the mark", NEVER_RECURSES, 0, 1}};
  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    std::string rec_text = rec_module(c.attributes);
    bool found = false;
    bool back_is_declared = false;
    size_t borrows_kept = 0;
    size_t borrows_copied = 0;
    ASSERT_NO_FATAL_FAILURE(thin_lto({rec_text.c_str(), back_module},
      [&](const llvm::Module& optimized)
      {
        const llvm::Function* rec = optimized.getFunction("rec");
        if(rec == nullptr || rec->isDeclaration())
          return;
        found = true;
        const llvm::Function* back = optimized.getFunction("back");
        back_is_declared = back != nullptr && back->isDeclaration();
        for(auto& block : *rec)
          for(auto& inst : block)
            if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
              if(pony::isGcRootBorrow(*call))
                (points_into_a_root_copy(call->getArgOperand(0)) ?
                  borrows_copied : borrows_kept)++;
      }));
    ASSERT_TRUE(found);
    ASSERT_TRUE(back_is_declared);
    EXPECT_EQ(c.borrows_kept, borrows_kept);
    EXPECT_EQ(c.borrows_copied, borrows_copied);
  }
}

TEST_F(CopyStackRootsTest, PluginMakesNoRootCopyAtO0)
{
  // libponylto registers CopyStackRoots, as it registers HeapToStack, only for
  // an optimized build. LLVM's O0 pipeline builder also calls the CGSCC
  // callbacks, so only the plugin's level check keeps the pass out of an O0
  // build.
  ASSERT_NO_FATAL_FAILURE(parse(Poll(borrow("%object") +
    "call void @gc_finish_roots(ptr %marking, ptr %root)\n").ir()));
  Analyses analyses;
  getPonyLTOPluginInfo().RegisterPassBuilderCallbacks(analyses.passes);
  llvm::ModulePassManager pipeline =
    analyses.passes.buildO0DefaultPipeline(llvm::OptimizationLevel::O0);
  pipeline.run(*module, analyses.modules);
  ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_EQ(0u, calls_to("llvm.memcpy").size());
  EXPECT_EQ(1u, object_borrows());
}

// A CGSCC pass that counts the rounds that LLVM runs on the SCC of @f.
struct CountRounds : llvm::PassInfoMixin<CountRounds>
{
  size_t* rounds;

  llvm::PreservedAnalyses run(llvm::LazyCallGraph::SCC& scc,
    llvm::CGSCCAnalysisManager&, llvm::LazyCallGraph&, llvm::CGSCCUpdateResult&)
  {
    for(llvm::LazyCallGraph::Node& node : scc)
      if(node.getFunction().getName() == "f")
        (*rounds)++;
    return llvm::PreservedAnalyses::all();
  }
};

TEST_F(CopyStackRootsTest, DoesNotMakeLLVMRepeatTheSCCsPipeline)
{
  // CopyStackRoots must not make LLVM run the SCC's pipeline again (see
  // CopyStackRoots::run).
  ASSERT_NO_FATAL_FAILURE(parse(Poll(borrow("%object") +
    "call void @gc_finish_roots(ptr %marking, ptr %root)\n").ir()));
  size_t rounds = 0;
  llvm::CGSCCPassManager scc_passes;
  scc_passes.addPass(CountRounds{{}, &rounds});
  scc_passes.addPass(pony::CopyStackRoots());
  Analyses analyses;
  llvm::ModulePassManager module_passes;
  module_passes.addPass(llvm::createModuleToPostOrderCGSCCPassAdaptor(
    llvm::createDevirtSCCRepeatedPass(std::move(scc_passes), 4)));
  module_passes.run(*module, analyses.modules);
  ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_EQ(1u, calls_to("llvm.memcpy").size());
  EXPECT_EQ(1u, rounds);
}

// A CGSCC pass that records whether @f's MemorySSA is cached.
struct RecordMemorySSA : llvm::PassInfoMixin<RecordMemorySSA>
{
  bool* cached;

  llvm::PreservedAnalyses run(llvm::LazyCallGraph::SCC& scc,
    llvm::CGSCCAnalysisManager& analyses, llvm::LazyCallGraph& graph,
    llvm::CGSCCUpdateResult&)
  {
    auto& functions = analyses.getResult<
      llvm::FunctionAnalysisManagerCGSCCProxy>(scc, graph).getManager();
    for(llvm::LazyCallGraph::Node& node : scc)
      if(node.getFunction().getName() == "f")
        *cached = functions.getCachedResult<llvm::MemorySSAAnalysis>(
          node.getFunction()) != nullptr;
    return llvm::PreservedAnalyses::all();
  }
};

TEST_F(CopyStackRootsTest, InvalidatesTheAnalysesOfAFunctionItChanges)
{
  // A later pass in the same CGSCC pipeline must not use a memory analysis of
  // @f from before the pass made a root copy.
  ASSERT_NO_FATAL_FAILURE(parse(Poll(borrow("%object") +
    "call void @gc_finish_roots(ptr %marking, ptr %root)\n").ir()));
  bool cached_before = false;
  bool cached_after = true;
  llvm::CGSCCPassManager scc_passes;
  scc_passes.addPass(llvm::createCGSCCToFunctionPassAdaptor(
    llvm::RequireAnalysisPass<llvm::MemorySSAAnalysis, llvm::Function>()));
  scc_passes.addPass(RecordMemorySSA{{}, &cached_before});
  scc_passes.addPass(pony::CopyStackRoots());
  scc_passes.addPass(RecordMemorySSA{{}, &cached_after});
  ASSERT_NO_FATAL_FAILURE(run_on_each_scc(std::move(scc_passes)));
  EXPECT_EQ(1u, calls_to("llvm.memcpy").size());
  EXPECT_TRUE(cached_before);
  EXPECT_FALSE(cached_after);
}

TEST_F(CopyStackRootsTest, DoesNotCopyARootCopy)
{
  // When LLVM runs CopyStackRoots on @f again, the finishing call already
  // receives a borrow of a root copy. The memcpy into the root copy is a use
  // that only_roots_take_its_address rejects, so the pass doesn't copy the root
  // copy here even without its check for the root-copy metadata.
  ASSERT_NO_FATAL_FAILURE(copy_roots(Poll(borrow("%object") +
    "call void @gc_finish_roots(ptr %marking, ptr %root)\n").ir()));
  ASSERT_NO_FATAL_FAILURE(run_copy_stack_roots());
  ASSERT_EQ(1u, calls_to("llvm.memcpy").size());
  auto finishes = calls_to("gc_finish_roots");
  ASSERT_EQ(1u, finishes.size());
  llvm::AllocaInst* copy = copy_through_borrow(finishes[0]);
  ASSERT_NE(nullptr, copy);
  auto* memcpy = llvm::cast<llvm::MemCpyInst>(calls_to("llvm.memcpy")[0]);
  EXPECT_EQ(copy, memcpy->getRawDest());
  EXPECT_EQ("object", memcpy->getRawSource()->getName());
}

TEST_F(CopyStackRootsTest, DoesNotCopyARootCopyThatStoresFill)
{
  // After SROA splits an object, stores in place of the memcpy fill its root
  // copy. Only stores and a borrow use the root copy, as they would use an
  // object that the pass copies.
  ASSERT_NO_FATAL_FAILURE(copy_roots(Poll(
    "call void @llvm.lifetime.start.p0(ptr %copy)\n"
    "store i64 1, ptr %copy\n" + borrow("%copy") +
    "call void @gc_finish_roots(ptr %marking, ptr %root)\n")
    .with_entry("%copy = alloca [32 x i8], align 16" +
      slot_metadata(Slot::root_copy) + "\n")
    .ir()));
  EXPECT_EQ(0u, calls_to("llvm.memcpy").size());
  EXPECT_EQ(1u, copy_borrows());
}

// A function @f that allocates a 32-byte object %x with pony_alloc_small and
// runs `body`, which can use %x and a 32-byte stack slot %copy of the kind
// `slot`.
static std::string allocation_with(const std::string& body, Slot slot)
{
  return std::string(R"(
    declare ptr @pony_alloc_small(ptr, i32)
    declare void @llvm.memcpy.p0.p0.i64(ptr, ptr, i64, i1)
    declare void @llvm.lifetime.start.p0(ptr)
    declare void @llvm.lifetime.end.p0(ptr)
    declare void @gc_finish_roots(ptr, ptr captures(none)) )" FINISH_ROOTS R"(
    define void @f(ptr %ctx) {
    entry:
      %copy = alloca [32 x i8], align 8)") + slot_metadata(slot) + R"(
      %object = alloca [32 x i8], align 8
      %x = call ptr @pony_alloc_small(ptr %ctx, i32 0)
  )" + body + R"(
      ret void
    }
    !0 = !{}
  )";
}

// Stores %x into a field of %copy and borrows %copy as %root, for `use`.
static std::string store_into_copy_borrowed(const std::string& use)
{
  return "%field = getelementptr i8, ptr %copy, i64 8\n"
    "call void @llvm.lifetime.start.p0(ptr %copy)\n"
    "store ptr %x, ptr %field\n" + borrow("%copy") + use +
    "call void @llvm.lifetime.end.p0(ptr %copy)\n";
}

TEST_F(CopyStackRootsTest, HeapToStackTreatsARootCopyAsABorrow)
{
  // %x is stored into a field of the stack object %object, which a finishing
  // call reads through a root copy, or into the root copy itself, which is what
  // SROA leaves after it splits %object after inlining. Only the trace reads a
  // root copy, so %x moves to the stack. Any other slot that a call receives
  // keeps %x on the heap.
  const std::string copy_object =
    "%field = getelementptr i8, ptr %object, i64 8\n"
    "store ptr %x, ptr %field\n"
    "call void @llvm.lifetime.start.p0(ptr %copy)\n"
    "call void @llvm.memcpy.p0.p0.i64(ptr %copy, ptr %object, i64 32,"
    " i1 false)\n"
    "call void @gc_finish_roots(ptr null, ptr %copy)\n"
    "call void @llvm.lifetime.end.p0(ptr %copy)\n";
  const std::string store_into_copy =
    "%field = getelementptr i8, ptr %copy, i64 8\n"
    "call void @llvm.lifetime.start.p0(ptr %copy)\n"
    "store ptr %x, ptr %field\n"
    "call void @gc_finish_roots(ptr null, ptr %copy)\n"
    "call void @llvm.lifetime.end.p0(ptr %copy)\n";
  // SROA can split %object and copy one part into an offset of the root copy.
  const std::string copy_part =
    "%field = getelementptr i8, ptr %object, i64 8\n"
    "store ptr %x, ptr %field\n"
    "%to = getelementptr i8, ptr %copy, i64 8\n"
    "call void @llvm.lifetime.start.p0(ptr %copy)\n"
    "call void @llvm.memcpy.p0.p0.i64(ptr %to, ptr %field, i64 8, i1 false)\n"
    "call void @gc_finish_roots(ptr null, ptr %copy)\n"
    "call void @llvm.lifetime.end.p0(ptr %copy)\n";
  // The finishing call can receive the root copy through a phi.
  const std::string store_through_phi =
    "%field = getelementptr i8, ptr %copy, i64 8\n"
    "store ptr %x, ptr %field\n"
    "br label %join\n"
    "join:\n"
    "%root = phi ptr [ %copy, %entry ]\n"
    "call void @gc_finish_roots(ptr null, ptr %root)\n";
  // The phi can also pass on its own value from the previous iteration.
  const std::string store_through_loop_phi =
    "%field = getelementptr i8, ptr %copy, i64 8\n"
    "store ptr %x, ptr %field\n"
    "br label %join\n"
    "join:\n"
    "%root = phi ptr [ %copy, %entry ], [ %root, %join ]\n"
    "call void @gc_finish_roots(ptr null, ptr %root)\n"
    "%again = icmp eq ptr %ctx, null\n"
    "br i1 %again, label %join, label %done\n"
    "done:\n";
  // The finishing call can receive the root copy through a borrow.
  const std::string store_through_borrow = store_into_copy_borrowed(
    "call void @gc_finish_roots(ptr null, ptr %root)\n");
  // A slot that something other than a finishing call reads is not a root copy,
  // whatever its metadata.
  const std::string store_then_load = store_into_copy +
    "%read = load ptr, ptr %field\n";
  const std::string store_then_phi_load =
    "%field = getelementptr i8, ptr %copy, i64 8\n"
    "store ptr %x, ptr %field\n"
    "br label %join\n"
    "join:\n"
    "%root = phi ptr [ %copy, %entry ]\n"
    "%read = load ptr, ptr %root\n";
  const std::string store_then_escape = store_into_copy +
    "store ptr %copy, ptr %object\n"
    "call void @gc_finish_roots(ptr null, ptr %object)\n";
  const std::string store_then_borrow_elsewhere = store_into_copy_borrowed(
    "%read = load ptr, ptr %root\n");
  // A memcpy that reads the slot passes %x on to a slot that a load reads.
  const std::string store_then_copy_out = store_into_copy +
    "call void @llvm.memcpy.p0.p0.i64(ptr %object, ptr %copy, i64 32,"
    " i1 false)\n"
    "%read = load ptr, ptr %object\n";
  const std::string store_then_variable_offset =
    "%field = getelementptr i8, ptr %copy, i64 8\n"
    "store ptr %x, ptr %field\n"
    "%index = ptrtoint ptr %ctx to i64\n"
    "%anywhere = getelementptr i8, ptr %copy, i64 %index\n"
    "call void @gc_finish_roots(ptr null, ptr %anywhere)\n";
  struct Case
  {
    const char* name;
    const std::string& body;
    Slot slot;
    bool promoted;
  };
  const Case cases[] = {
    {"object copied into a root copy", copy_object, Slot::root_copy, true},
    {"object copied into another slot", copy_object, Slot::ordinary, false},
    {"stored into a root copy", store_into_copy, Slot::root_copy, true},
    {"stored into another slot", store_into_copy, Slot::ordinary, false},
    {"part copied into an offset of a root copy", copy_part, Slot::root_copy,
      true},
    {"part copied into an offset of another slot", copy_part, Slot::ordinary,
      false},
    {"stored into a root copy that a phi passes on", store_through_phi,
      Slot::root_copy, true},
    {"stored into a root copy that a loop-carried phi passes on",
      store_through_loop_phi, Slot::root_copy, true},
    {"stored into a root copy that a borrow passes on", store_through_borrow,
      Slot::root_copy, true},
    {"stored into a root copy that a load reads", store_then_load,
      Slot::root_copy, false},
    {"stored into a root copy whose borrow a load reads",
      store_then_borrow_elsewhere, Slot::root_copy, false},
    {"stored into a root copy that a phi passes to a load",
      store_then_phi_load, Slot::root_copy, false},
    {"stored into a root copy whose address is stored", store_then_escape,
      Slot::root_copy, false},
    {"stored into a root copy that a memcpy reads", store_then_copy_out,
      Slot::root_copy, false},
    {"stored into a root copy passed at a variable offset",
      store_then_variable_offset, Slot::root_copy, false}};
  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    ASSERT_NO_FATAL_FAILURE(heap_to_stack(allocation_with(c.body, c.slot)));
    EXPECT_EQ(c.promoted ? 0u : 1u, calls_to("pony_alloc_small").size());
  }
}

// A function @f with a loop that allocates a 32-byte object %x on each
// iteration and stores `stored` (%x, or %prev, the object from the previous
// iteration) into a field of the 32-byte slot %slot of the kind `slot`, which
// the finishing call receives: directly when %slot is a root copy, and through
// a borrow otherwise.
static std::string loop_storing(const char* stored, Slot slot)
{
  return std::string(R"(
    declare ptr @pony_alloc_small(ptr, i32)
    declare void @gc_finish_roots(ptr, ptr captures(none)) )" FINISH_ROOTS R"(
    define void @f(ptr %ctx, i1 %c) {
    entry:
      %slot = alloca [32 x i8], align 8)") + slot_metadata(slot) + R"(
      br label %loop
    loop:
      %prev = phi ptr [ null, %entry ], [ %x, %loop ]
      %x = call ptr @pony_alloc_small(ptr %ctx, i32 0)
      %field = getelementptr i8, ptr %slot, i64 8
      store ptr )" + stored + R"(, ptr %field
  )" + (slot == Slot::root_copy ?
      "call void @gc_finish_roots(ptr null, ptr %slot)\n" :
      borrow("%slot") +
      "call void @gc_finish_roots(ptr null, ptr %root)\n") + R"(
      br i1 %c, label %loop, label %exit
    exit:
      ret void
    }
    !0 = !{}
  )";
}

// A function @f with a loop that allocates a 32-byte object %x on each
// iteration and stores it into a field of the 32-byte slot %slot, after `read`
// reads the field. When `read` runs, the field holds the previous iteration's
// object.
static std::string loop_reading_before_store(const std::string& read)
{
  return R"(
    declare ptr @pony_alloc_small(ptr, i32)
    declare void @llvm.memcpy.p0.p0.i64(ptr, ptr, i64, i1)
    declare void @gc_finish_roots(ptr, ptr captures(none)) )" FINISH_ROOTS R"(
    define void @f(ptr %ctx, i1 %c) {
    entry:
      %slot = alloca [32 x i8], align 8
      %copy = alloca [32 x i8], align 8)" + slot_metadata(Slot::root_copy) + R"(
      %field = getelementptr i8, ptr %slot, i64 8
      br label %loop
    loop:
      %x = call ptr @pony_alloc_small(ptr %ctx, i32 0)
  )" + read + R"(
      store ptr %x, ptr %field
      br i1 %c, label %loop, label %exit
    exit:
      ret void
    }
    !0 = !{}
  )";
}

TEST_F(CopyStackRootsTest,
  HeapToStackTreatsALoopCarriedObjectInARootCopyAsInABorrow)
{
  // A slot for %x would hold the next iteration's object while the trace still
  // reads %prev, so the allocation stays on the heap. HeapToStack gives the
  // same result with a root copy as with a borrow.
  struct Case
  {
    const char* name;
    const char* stored;
    bool promoted;
  };
  const Case cases[] = {
    {"this iteration's object", "%x", true},
    {"the previous iteration's object", "%prev", false}};
  for(const Case& c : cases)
    for(Slot slot : {Slot::root_copy, Slot::ordinary})
    {
      SCOPED_TRACE(std::string(c.name) +
        (slot == Slot::root_copy ? ", root copy" : ", borrow"));
      ASSERT_NO_FATAL_FAILURE(heap_to_stack(loop_storing(c.stored, slot)));
      EXPECT_EQ(c.promoted ? 0u : 1u, calls_to("pony_alloc_small").size());
    }
}

TEST_F(CopyStackRootsTest, HeapToStackGivesAPromotedAllocationNoLifetimeMarkers)
{
  // The trace runs between the allocation and the store, so it reads %slot
  // while %slot holds the address from the allocation's previous run.
  // HeapToStack::canStackAlloc allows that only while the promoted alloca has
  // no lifetime markers.
  ASSERT_NO_FATAL_FAILURE(heap_to_stack(loop_reading_before_store(
    borrow("%slot") + "call void @gc_finish_roots(ptr null, ptr %root)\n")));
  ASSERT_EQ(0u, calls_to("pony_alloc_small").size());
  EXPECT_EQ(0u, calls_to("llvm.lifetime").size());
}

TEST_F(CopyStackRootsTest,
  HeapToStackTreatsAnEarlierObjectReadInARootCopyAsInABorrow)
{
  // After the move, every iteration's object has the same address, so a load of
  // the field between the allocation and the store would return this
  // iteration's object in place of the previous one. So HeapToStack keeps %x on
  // the heap when such a load exists.
  // HeapToStack doesn't count a read by the trace through a borrow of %slot as
  // such a load, and it treats a memcpy of %slot into a root copy the same way.
  struct Case
  {
    const char* name;
    const char* read;
    bool promoted;
  };
  const Case cases[] = {
    {"load", "%read = load ptr, ptr %field\n", false},
    {"trace through a borrow",
      "%root = call ptr asm sideeffect \"\", \"=r,0\"(ptr %slot),"
      " " GC_BORROW " !0\n"
      "call void @gc_finish_roots(ptr null, ptr %root)\n", true},
    {"trace through a root copy",
      "call void @llvm.memcpy.p0.p0.i64(ptr %copy, ptr %slot, i64 32,"
      " i1 false)\n"
      "call void @gc_finish_roots(ptr null, ptr %copy)\n", true}};
  for(const Case& c : cases)
  {
    SCOPED_TRACE(c.name);
    ASSERT_NO_FATAL_FAILURE(heap_to_stack(loop_reading_before_store(c.read)));
    EXPECT_EQ(c.promoted ? 0u : 1u, calls_to("pony_alloc_small").size());
  }
}

}
