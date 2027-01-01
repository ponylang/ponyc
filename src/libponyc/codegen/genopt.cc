#include "genopt.h"
#include "genexe.h"
#include "genname.h"
#include "pony_section_names.h"
#include "../../common/runtime_names.h"
#include "../../common/lto_attributes.h"
#include "../../common/lto_metadata.h"

#include <string.h>

#include "llvm_config_begin.h"

#include <llvm/IR/Module.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/IntrinsicsX86.h>
#include <llvm/ADT/StringSet.h>

#include <llvm/IR/PassManager.h>
#include <llvm/Analysis/AliasAnalysis.h>
#include <llvm/Passes/PassBuilder.h>

#include <llvm/Analysis/CGSCCPassManager.h>
#include <llvm/Analysis/Lint.h>
#include <llvm/Transforms/IPO/Inliner.h>
#include <llvm/Transforms/IPO/MergeFunctions.h>
#include <llvm/Transforms/InstCombine/InstCombine.h>
#include <llvm/Transforms/Scalar/SROA.h>
#include <llvm/Transforms/Utils/ModuleUtils.h>

#include <llvm-c/DebugInfo.h>
#include <llvm/TargetParser/ARMTargetParser.h>

#include "../../common/new_object_checks.h"

#include "llvm_config_end.h"

#include "../ast/stringtab.h"
#include "ponyassert.h"

using namespace llvm;

bool intrinsic_keeps_no_pointer(LLVMValueRef func)
{
  auto* f = cast<Function>(unwrap(func));
  switch(f->getIntrinsicID())
  {
    case Intrinsic::not_intrinsic:
      return false;

    // LLVM declares that these access memory, but they only read a counter.
    case Intrinsic::readcyclecounter:
    case Intrinsic::x86_rdtsc:
      return true;

    default: {}
  }

  auto scalar = [](Type* t) {
    return t->isIntegerTy() || t->isFloatingPointTy();
  };
  FunctionType* ft = f->getFunctionType();
  auto* results = dyn_cast<StructType>(ft->getReturnType());
  bool scalar_result = (results != nullptr) ?
    llvm::all_of(results->elements(), scalar) : scalar(ft->getReturnType());
  if(!scalar_result || !llvm::all_of(ft->params(), scalar))
    return false;
  return Intrinsic::getAttributes(f->getContext(), f->getIntrinsicID(), ft)
    .getMemoryEffects().doesNotAccessMemory();
}

// Pass to replace pony_ctx calls in a dispatch function by the context passed
// to the function.
class DispatchPonyCtx : public PassInfoMixin<DispatchPonyCtx>
{
public:

  DispatchPonyCtx() : PassInfoMixin<DispatchPonyCtx>()
  {}

  PreservedAnalyses run(Function &f, FunctionAnalysisManager &am)
  {
    // Check if we're in a Dispatch function.
    StringRef name = f.getName();
    if(!name.ends_with("$Dispatch"))
      return PreservedAnalyses::all();

    pony_assert(f.arg_size() > 0);

    Value* ctx = &(*f.arg_begin());

    bool changed = false;

    for(auto block = f.begin(), end = f.end(); block != end; ++block)
    {
      for(auto iter = block->begin(), end = block->end(); iter != end; ++iter)
      {
        Instruction* inst = &(*iter);

        if(runOnInstruction(inst, ctx))
          changed = true;
      }
    }

    return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();
  }

  bool runOnInstruction(Instruction* inst, Value* ctx)
  {
    auto call_base = dyn_cast<CallBase>(inst);
    if (!call_base)
    {
      return false;
    }

    CallBase& call = *call_base;
    Function* fun = call.getCalledFunction();

    if(fun == NULL)
      return false;

    if(fun->getName().compare("pony_ctx") != 0)
      return false;

    inst->replaceAllUsesWith(ctx);

    return true;
  }
};

// A pass to group message sends in the same BasicBlock.
class MergeMessageSend : public PassInfoMixin<MergeMessageSend>
{
public:
  struct MsgFnGroup
  {
    BasicBlock::iterator alloc, trace, done, send;
  };

  enum MsgKind
  {
    MsgNone,
    MsgNoTrace,
    MsgTrace
  };

  compile_t* c;
  Function* send_next_fn;
  Function* msg_chain_fn;
  Function* sendv_single_fn;

  MergeMessageSend(compile_t* compiler) : PassInfoMixin<MergeMessageSend>()
  {
    c = compiler;
    send_next_fn = nullptr;
    msg_chain_fn = nullptr;
    sendv_single_fn = nullptr;
  }

  void doInitialization(Module& m)
  {
    if (send_next_fn != NULL) return;

    send_next_fn = m.getFunction("pony_send_next");
    msg_chain_fn = m.getFunction("pony_chain");
    sendv_single_fn = m.getFunction("pony_sendv_single");

    if(send_next_fn == NULL)
      send_next_fn = declareTraceNextFn(m);

    if(msg_chain_fn == NULL)
      msg_chain_fn = declareMsgChainFn(m);

    return;
  }

  PreservedAnalyses run(Function &f, FunctionAnalysisManager &am)
  {
    doInitialization(*f.getParent());

    bool changed = false;
    for (auto block = f.begin(), end = f.end(); block != end; ++block)
    {
      // |=, not ||: || short-circuits once changed is true, which would skip
      // runOnBasicBlock (and so the merging) for every later block in this
      // invocation.
      changed |= runOnBasicBlock(*block);
    }

    return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();
  }

  bool runOnBasicBlock(BasicBlock& b)
  {
    auto start = b.begin();
    auto end = b.end();
    bool changed = false;
    SmallVector<CallInst*, 16> sends;

    // This pass is written with the assumption that it is operating on send
    // code instruction sequences that look like they do when coming fresh out
    // of LLVM IR generation in the CodeGen pass.
    // Thus, it is not safe to run this pass on blocks where it has already run,
    // or more specifically, blocks stitched together from combined blocks where
    // the pass has been run on some of the constituent blocks (e.g. a block
    // inlined from an already-optimised function). Re-running over its own
    // output corrupts already-chained sends and trips the makeMsgChains
    // assertions (#3784, #5589).
    // So here we check for the presence of any call to pony_send_next or
    // pony_chain, which are produced nowhere else and so mark a block whose
    // sends this pass has already chained or trace-merged. (A block whose sends
    // were only reordered -- e.g. consecutive non-tracing sends to different
    // destinations -- leaves no such marker, but it is re-run-safe: those sends
    // are never chained, so the makeMsgChains invariant still holds.) If we find
    // a marker, we bail out without modifying the block.
    // This match is by function name and deliberately does NOT go through
    // findCallTo: findCallTo only considers calls tagged with PONY_MD_MSGSEND
    // metadata, and the pony_chain calls makeMsgChains creates carry no such
    // metadata. A metadata-filtered check therefore misses chain-only output
    // and lets the pass re-run on an already-merged block.
    bool already_ran = false;
    for(auto iter = start; iter != end; ++iter)
    {
      auto call = dyn_cast<CallBase>(&*iter);
      if(call == NULL)
        continue;

      Function* fun = call->getCalledFunction();
      if((fun != NULL) && (fun->getName().compare("pony_send_next") == 0 ||
        fun->getName().compare("pony_chain") == 0))
      {
        already_ran = true;
        break;
      }
    }
    if(already_ran)
      return false;

    while(start != end)
    {
      MsgFnGroup first;
      MsgKind first_kind = findMsgSend(start, end, true, first);

      switch(first_kind)
      {
        case MsgNone:
          start = end;
          break;

        default:
        {
          sends.push_back(cast<CallInst>(&(*first.send)));
          bool stop = false;

          while(!stop)
          {
            MsgFnGroup next;
            MsgKind next_kind = findMsgSend(std::next(first.send), end, false,
              next);

            switch(next_kind)
            {
              case MsgNone:
                stop = true;
                break;

              default:
                sends.push_back(cast<CallInst>(&(*next.send)));
                mergeMsgSend(first, next, first_kind, next_kind);
                first = next;
                first_kind = next_kind;
                changed = true;
                break;
            }
          }

          sends.push_back(nullptr);
          start = std::next(first.send);
          break;
        }
      }
    }

    if(!sends.empty())
      makeMsgChains(sends);

    return changed;
  }

  MsgKind findMsgSend(BasicBlock::iterator start, BasicBlock::iterator end,
    bool can_pass_writes, MsgFnGroup& out_calls)
  {
    auto alloc = findCallTo("pony_alloc_msg", start, end, can_pass_writes);

    if(alloc == end)
      return MsgNone;

    decltype(alloc) trace;
    size_t fn_index;

    std::tie(trace, fn_index) =
      findCallTo(std::vector<StringRef>{"pony_gc_send", "pony_sendv",
        "pony_sendv_single"}, std::next(alloc), end, true);

    switch(fn_index)
    {
      case (size_t)-1:
        return MsgNone;

      case 0:
        break;

      default:
        out_calls.alloc = alloc;
        out_calls.send = trace;
        return MsgNoTrace;
    }

    auto done = findCallTo("pony_send_done", std::next(trace), end, true);

    if(done == end)
      return MsgNone;

    auto send = findCallTo(std::vector<StringRef>{"pony_sendv",
      "pony_sendv_single"}, std::next(done), end, true).first;

    if(send == end)
      return MsgNone;

    out_calls.alloc = alloc;
    out_calls.trace = trace;
    out_calls.done = done;
    out_calls.send = send;
    return MsgTrace;
  }

  BasicBlock::iterator findCallTo(StringRef name,
    BasicBlock::iterator start, BasicBlock::iterator end, bool can_pass_writes)
  {
    return findCallTo(std::vector<StringRef>{name}, start, end, can_pass_writes).first;
  }

  std::pair<BasicBlock::iterator, size_t> findCallTo(
      std::vector<StringRef> const& names, BasicBlock::iterator start,
    BasicBlock::iterator end, bool can_pass_writes)
  {
    for(auto iter = start; iter != end; ++iter)
    {
      if(iter->getMetadata(PONY_MD_MSGSEND) != NULL)
      {
        auto call_base = dyn_cast<CallBase>(&*iter);
        if (!call_base)
          continue;

        CallBase& call = *call_base;

        Function* fun = call.getCalledFunction();
        pony_assert(fun != NULL);

        for(size_t i = 0; i < names.size(); i++)
        {
          if(fun->getName().compare(names[i]) == 0)
            return {iter, i};
        }
      }

      if(!can_pass_writes && iter->mayWriteToMemory())
        break;
    }

    return {end, -1};
  }

  void mergeMsgSend(MsgFnGroup& first, MsgFnGroup& next, MsgKind first_kind,
    MsgKind& next_kind)
  {
    pony_assert((first_kind != MsgNone) && (next_kind != MsgNone));

    if(first_kind == MsgNoTrace)
    {
      auto src = first.send;
      auto dst = next.send;

      while(1)
      {
        auto prev = std::prev(src);
        src->moveBefore(dst);

        if(prev->getMetadata(PONY_MD_MSGSEND) == NULL)
          break;

        auto call_base = dyn_cast<CallBase>(&*prev);
        if (!call_base)
          break;
        CallBase& call = *call_base;

        auto fun = call.getCalledFunction();
        pony_assert(fun != NULL);

        if(fun->getName().compare("pony_alloc_msg") == 0)
          break;

        dst = src;
        src = prev;
      }
    } else {
      auto iter = first.alloc;

      while(iter != first.trace)
      {
        auto& inst = (*iter++);
        inst.moveBefore(next.alloc);
      }

      if(next_kind == MsgNoTrace)
      {
        auto first_send_post = std::next(first.send);

        while(iter != first_send_post)
        {
          auto& inst = *(iter++);
          if(inst.getOpcode() == Instruction::Call)
            inst.moveBefore(next.send);
        }

        next.trace = first.trace;
        next.done = first.done;
        next_kind = MsgTrace;
      } else {
        while(iter != first.done)
        {
          auto& inst = *(iter++);
          if(inst.getOpcode() == Instruction::Call)
            inst.moveBefore(next.trace);
        }

        iter++;
        first.done->eraseFromParent();

        auto call_base = dyn_cast<CallBase>(&*next.trace);
        CallBase& call = *call_base;

        call.setCalledFunction(send_next_fn);

        auto first_send_post = std::next(first.send);
        auto next_done_post = std::next(next.done);

        while(iter != first_send_post)
        {
          auto& inst = *(iter++);
          if(inst.getOpcode() == Instruction::Call)
            inst.moveBefore(next_done_post);
        }

        next.trace = first.trace;
      }
    }
  }

  bool makeMsgChains(SmallVector<CallInst*, 16> const& sends)
  {
    if(sends.size() < 2)
      return false;

    auto iter = std::begin(sends);
    auto next = std::next(iter);
    Value* chain_start = nullptr;
    bool is_single = false;
    bool changed = false;

    while(true)
    {
      pony_assert(*iter != nullptr);

      if((next == std::end(sends)) || (*next == nullptr))
      {
        if(chain_start != nullptr)
        {
          (*iter)->setArgOperand(2, chain_start);
          chain_start = nullptr;

          if(is_single)
          {
            pony_assert(sendv_single_fn != nullptr);
            (*iter)->setCalledFunction(sendv_single_fn);
            is_single = false;
          }
        }

        if(next == std::end(sends))
          break;

        iter = std::next(next);

        if(iter == std::end(sends))
          break;

        next = std::next(iter);
        continue;
      }

      auto prev_msg = (*iter)->getArgOperand(2);
      auto next_msg = (*next)->getArgOperand(2);

      pony_assert(prev_msg == (*iter)->getArgOperand(3));
      pony_assert(next_msg == (*next)->getArgOperand(3));

      if((*iter)->getArgOperand(1) == (*next)->getArgOperand(1))
      {
        if((*iter)->getCalledFunction() == sendv_single_fn)
          is_single = true;

        auto chain_call = CallInst::Create(msg_chain_fn, {prev_msg, next_msg},
          "", (*iter)->getIterator());
        chain_call->setTailCall();
        (*iter)->eraseFromParent();

        if(chain_start == nullptr)
        {
          chain_start = prev_msg;
          changed = true;
        }
      } else if(chain_start != nullptr) {
        (*iter)->setArgOperand(2, chain_start);
        chain_start = nullptr;

        if(is_single)
        {
          pony_assert(sendv_single_fn != nullptr);
          (*iter)->setCalledFunction(sendv_single_fn);
          is_single = false;
        }
      }

      iter = next;
      next = std::next(iter);
    }

    return changed;
  }

  Function* declareTraceNextFn(Module& m)
  {
    // Two params (ctx, destination actor) to match pony_gc_send: when this pass
    // rewrites a later message's pony_gc_send into pony_send_next via
    // setCalledFunction, the destination operand is preserved so each merged
    // message keeps its own self-send classification.
    FunctionType* fn_type = FunctionType::get(unwrap(c->void_type),
      {unwrap(c->ptr), unwrap(c->ptr)}, false);
    Function* fn = Function::Create(fn_type, Function::ExternalLinkage,
      "pony_send_next", &m);

    fn->addFnAttr(Attribute::NoUnwind);
    // The destination actor (param index 1) is only stored/compared, never
    // dereferenced -- matches pony_gc_send's second-argument attribute.
    fn->addParamAttr(1, Attribute::ReadNone);
    return fn;
  }

  Function* declareMsgChainFn(Module& m)
  {
    FunctionType* fn_type = FunctionType::get(unwrap(c->void_type),
      {unwrap(c->ptr), unwrap(c->ptr)}, false);
    Function* fn = Function::Create(fn_type, Function::ExternalLinkage,
      "pony_chain", &m);

    fn->addFnAttr(Attribute::NoUnwind);
    fn->setOnlyAccessesArgMemory();
    // pony_chain(prev, next) reads and writes *prev (prev->next) but never
    // stores the prev pointer itself, so prev (param 0) does not escape. It
    // stores the next pointer into prev->next -- so next is captured and must
    // not be marked captures(none) -- but never dereferences *next, so next
    // (param 1) is ReadNone. addParamAttr is 0-based.
    fn->addParamAttr(0,
      Attribute::getWithCaptureInfo(m.getContext(), CaptureInfo::none()));
    fn->addParamAttr(1, Attribute::ReadNone);
    return fn;
  }
};

// Adds a table that keeps `functions` in the module for a pass that looks for
// the metadata `kind`.
static void add_table(Module &module, ArrayRef<Constant*> functions,
  const char* kind, ArrayRef<Metadata*> operands)
{
  auto* type = ArrayType::get(functions.front()->getType(), functions.size());
  auto* table = new GlobalVariable(module, type, true,
    GlobalValue::PrivateLinkage, ConstantArray::get(type, functions), kind);
  table->setMetadata(kind, MDNode::get(module.getContext(), operands));
  appendToCompilerUsed(module, {table});
}

static void keep_gc_entry_pairs(Module &module)
{
  SmallVector<Constant*, 32> entries;
  for(Function &collecting : module)
  {
    Attribute attr = collecting.getFnAttribute(PONY_ATTR_GC_ORIGINAL);
    if(!attr.isValid() || collecting.isDeclaration())
      continue;
    Function* ordinary = module.getFunction(attr.getValueAsString());
    if((ordinary != nullptr) && !ordinary->isDeclaration())
    {
      entries.push_back(ordinary);
      entries.push_back(&collecting);
    }
    collecting.removeFnAttr(PONY_ATTR_GC_ORIGINAL);
  }
  if(entries.empty())
    return;

  // Runs after MergeFunctionsPass so PONY_ATTR_GC_ORIGINAL keeps collecting
  // copies of different ordinary methods from merging, and so MergeFunctions
  // cannot replace an ordinary method in the table with a survivor that has a
  // different LLVM signature.
  //
  // The table takes the address of both functions. That keeps LLVM from
  // changing either one in place to fit only its current callers, for example
  // by adding argument attributes derived from those callers, changing its
  // signature, propagating constant arguments across calls, or replacing its
  // returned value with poison. That matters because GC call redirection later
  // adds callers to the ordinary method. The table doesn't stop function
  // specialization from cloning either function, and calls moved to a clone
  // are outside the table. A call that function specialization moves to a
  // clone passes the same frame: a frame record that the caller fills with its
  // roots, or the caller's own parent frame. The table also doesn't stop
  // dead-argument elimination from replacing an argument that a function never
  // uses with poison at its call sites. GC call redirection
  // (src/common/gc_call_redirect.h) and LowerGcMaps
  // (src/libponylto/gc_maps.cc) have to handle such calls.
  add_table(module, entries, PONY_MD_GC_PAIRS, {});
}

// Prepares the module for the link-time \noalloc\ check. The check has to tell
// the functions that ponyc generated from C functions. It also needs every
// \noalloc\ function, but LTO deletes a function once it has inlined every call
// to it. A table keeps them, and NoAllocCheck removes the table. The functions
// themselves can't be in llvm.compiler.used: LTO doesn't internalize a symbol
// that is in that list, so they would stay in the program after the check. The
// tables of virtual calls (mark_virtual_call in gencall.c) keep the functions
// that those calls can run in the same way.
static void prepare_noalloc_check(Module &module)
{
  SmallVector<Constant*, 8> functions;
  SmallVector<GlobalValue*, 8> tables;

  for(GlobalVariable &global : module.globals())
  {
    if((global.getMetadata(PONY_MD_VIRTUAL_TARGETS) != nullptr) ||
      (global.getMetadata(PONY_MD_NOALLOC_VIRTUAL_TARGETS) != nullptr))
      tables.push_back(&global);
  }

  appendToCompilerUsed(module, tables);

  for(Function &function : module)
  {
    if(function.isDeclaration())
      continue;

    function.addFnAttr(PONY_ATTR_GENERATED);

    if(function.hasFnAttribute(PONY_ATTR_NOALLOC))
      functions.push_back(&function);
  }

  if(functions.empty())
    return;

  add_table(module, functions, PONY_MD_NOALLOC_METHODS, {});
}

// On a call that hold_noalloc_calls changed.
static const char* const held_call = "pony.held_call";

// KeepNoAllocCalls (libponylto) decides at link time where LTO can inline a
// \noalloc\ function. If a function that nothing checks had the code of the
// \noalloc\ function already, there would be no call to decide about. That code
// could also keep an allocation that LTO removes from the \noalloc\ function
// itself. So mark such calls noinline until ponyc's own passes have run. An
// indirect call can become one of them on the way.
static void hold_noalloc_calls(Module &module)
{
  for(Function &function : module)
  {
    if(function.hasFnAttribute(PONY_ATTR_NOALLOC))
      continue;

    for(Instruction &inst : instructions(function))
    {
      auto* call = dyn_cast<CallBase>(&inst);

      if((call == nullptr) || call->isNoInline())
        continue;

      auto* callee =
        dyn_cast<Function>(call->getCalledOperand()->stripPointerCasts());

      if((callee != nullptr) ? !callee->hasFnAttribute(PONY_ATTR_NOALLOC) :
        !call->isIndirectCall())
        continue;

      call->setIsNoInline();
      call->addFnAttr(Attribute::get(call->getContext(), held_call));
    }
  }
}

static void release_noalloc_calls(Module &module)
{
  for(Function &function : module)
  {
    for(Instruction &inst : instructions(function))
    {
      auto* call = dyn_cast<CallBase>(&inst);

      if((call == nullptr) || !call->getAttributes().hasFnAttr(held_call))
        continue;

      call->removeFnAttr(Attribute::NoInline);
      call->removeFnAttr(held_call);
    }
  }
}

static bool pony_opt_module(compile_t* c, LLVMModuleRef module,
  LLVMDIBuilderRef di)
{
  errors_t* errors = c->opt->check.errors;

  LLVMDIBuilderFinalize(di);

  {
    PassBuilder PB;
    LoopAnalysisManager LAM;
    FunctionAnalysisManager FAM;
    CGSCCAnalysisManager CGAM;
    ModuleAnalysisManager MAM;

    FAM.registerPass([&] { return PB.buildDefaultAAPipeline(); });

    PB.registerModuleAnalyses(MAM);
    PB.registerCGSCCAnalyses(CGAM);
    PB.registerFunctionAnalyses(FAM);
    PB.registerLoopAnalyses(LAM);
    PB.crossRegisterProxies(LAM, FAM, CGAM, MAM);

    ModulePassManager MPM;
    bool hold_calls = c->opt->release && c->has_noalloc;

    if(hold_calls)
      hold_noalloc_calls(*unwrap(module));

    if(c->opt->release)
    {
      unwrap(module)->addModuleFlag(Module::Max,
        PONY_MODULE_FLAG_MIDBEHAVIOR_GC, 1u);
      prepare_noalloc_check(*unwrap(module));
      FunctionPassManager canon;
      canon.addPass(SROAPass(SROAOptions::ModifyCFG));
      canon.addPass(InstCombinePass());
      MPM.addPass(createModuleToFunctionPassAdaptor(std::move(canon)));

      CGSCCPassManager CGPM;
      CGPM.addPass(InlinerPass());
      MPM.addPass(createModuleToPostOrderCGSCCPassAdaptor(std::move(CGPM)));

      FunctionPassManager pony_fn;
      // After the inliner, so that a method's store sits in the function that
      // allocates the object.
      pony_fn.addPass(pony::RemoveNativeStoreChecksOfNewObjects());
      pony_fn.addPass(DispatchPonyCtx());
      pony_fn.addPass(MergeMessageSend(c));
      MPM.addPass(createModuleToFunctionPassAdaptor(std::move(pony_fn)));

      // Instantiations of a generic often compile to identical bodies. Keeping
      // one body for each group of identical functions shrinks the bitcode the
      // linker has to process.
      MPM.addPass(MergeFunctionsPass());
    }

    if(c->opt->lint_llvm)
      MPM.addPass(createModuleToFunctionPassAdaptor(LintPass(false)));

    MPM.run(*unwrap(module), MAM);

    if(c->opt->release)
      keep_gc_entry_pairs(*unwrap(module));

    if(hold_calls)
      release_noalloc_calls(*unwrap(module));
  }

  if(c->opt->verify)
  {
    size_t mod_name_len = 0;
    const char* mod_name = LLVMGetModuleIdentifier(module, &mod_name_len);
    if(c->opt->verbosity >= VERBOSITY_MINIMAL)
      fprintf(stderr, "Verifying %s\n", mod_name);

    char* msg = NULL;

    if(LLVMVerifyModule(module, LLVMPrintMessageAction, &msg) != 0)
    {
      errorf(errors, NULL, "Module verification failed: %s", msg);
      errorf_continue(errors, NULL,
        "Please file an issue ticket. Use --noverify to bypass this error.");
      LLVMDisposeMessage(msg);
      return false;
    }

    if(msg != NULL)
      LLVMDisposeMessage(msg);
  }

  return true;
}

// With a module for each package, a table of virtual targets can be in another
// module than its functions. If LLVM then replaces a function with an equal one
// in the vtables, that table still has the first one. So give the module of the
// functions a table that changes together with its vtables.
static void keep_target_names(compile_t* c)
{
  // The functions that a table or a vtable can have, and the name that the
  // table has for them. For a machine word, the vtable has a function that
  // unboxes the receiver and calls the one in the table.
  StringMap<StringRef> targets;

  for(size_t i = 0; i < c->per_module_count; i++)
  {
    Module &module = *unwrap(c->per_module_states[i].module);

    for(GlobalVariable &global : module.globals())
    {
      if((global.getMetadata(PONY_MD_VIRTUAL_TARGETS) == nullptr) &&
        (global.getMetadata(PONY_MD_NOALLOC_VIRTUAL_TARGETS) == nullptr))
        continue;

      for(Use &use : global.getInitializer()->operands())
      {
        const char* name = stringtab(c->opt->strtab,
          use->getName().str().c_str());
        targets[name] = name;
        targets[genname_unbox(name, c->opt->strtab)] = name;
      }
    }
  }

  if(targets.empty())
    return;

  for(size_t i = 0; i < c->per_module_count; i++)
  {
    Module &module = *unwrap(c->per_module_states[i].module);
    SmallVector<Constant*, 16> functions;
    SmallVector<Metadata*, 16> names;

    for(Function &function : module)
    {
      auto it = targets.find(function.getName());

      if(function.isDeclaration() || (it == targets.end()))
        continue;

      functions.push_back(&function);
      names.push_back(MDString::get(module.getContext(), it->second));
    }

    if(functions.empty())
      continue;

    add_table(module, functions, PONY_MD_TARGET_NAMES, names);
  }
}

bool pony_specific_opt(compile_t* c)
{
  if(c->per_module_count > 0)
  {
    if(!c->opt->fat_lto)
      keep_target_names(c);

    for(size_t i = 0; i < c->per_module_count; i++)
    {
      if(!pony_opt_module(c, c->per_module_states[i].module,
        c->per_module_states[i].di))
        return false;
    }
    return true;
  }

  return pony_opt_module(c, c->module, c->di);
}

static Triple::ArchType arch_family(Triple::ArchType arch)
{
  switch(arch)
  {
    case Triple::thumb: return Triple::arm;
    case Triple::thumbeb: return Triple::armeb;
    default: return arch;
  }
}

// True if the triple's environment gives an ARM float ABI.
static bool names_arm_float_abi(const Triple& triple)
{
  switch(triple.getEnvironment())
  {
    case Triple::EABI:
    case Triple::EABIHF:
    case Triple::GNUEABI:
    case Triple::GNUEABIT64:
    case Triple::GNUEABIHF:
    case Triple::GNUEABIHFT64:
    case Triple::MuslEABI:
    case Triple::MuslEABIHF:
      return true;

    default:
      return false;
  }
}

// The first of the C library, ARM float ABI and x86-64 ABI (x32 or 64-bit) in
// which o differs from t, as a near-miss value, or RUNTIME_MATCH when none
// differs. A runtime names musl in its triple because the runtime build
// (PONY_RUNTIME_TRIPLE in the top-level CMakeLists.txt) writes it there on a
// musl host; without that, ponyc would read every runtime built on a musl host
// as glibc.
// When float_abi_unnamed_matches is true, an o whose environment gives no
// float ABI matches either float ABI.
static runtime_match_t abi_difference(const Triple& o, const Triple& t,
  bool target_is_musl, bool float_abi_unnamed_matches)
{
  if(t.isOSLinux() && (o.isMusl() != target_is_musl))
    return RUNTIME_OTHER_LIBC;

  if((t.isARM() || t.isThumb()) &&
    (names_arm_float_abi(o) || !float_abi_unnamed_matches) &&
    (o.isHardFloatABI() != t.isHardFloatABI()))
    return RUNTIME_OTHER_FLOAT_ABI;

  if(o.isX32() != t.isX32())
    return RUNTIME_OTHER_X32;

  return RUNTIME_MATCH;
}

bool target_abi_matches(const char* other, const char* target,
  bool target_is_musl)
{
  // Some toolchains name a hard-float GCC with an environment that gives no
  // float ABI, such as OpenWrt's arm-openwrt-linux-muslgnueabi, which LLVM
  // reads as plain musl.
  return abi_difference(Triple(Triple::normalize(other)),
    Triple(Triple::normalize(target)), target_is_musl, true) == RUNTIME_MATCH;
}

const char* runtime_match_reason(runtime_match_t match)
{
  switch(match)
  {
    case RUNTIME_OTHER_LIBC: return "another C library";
    case RUNTIME_OTHER_FLOAT_ABI: return "another ARM float ABI";
    case RUNTIME_OTHER_X32: return "the other x86-64 ABI, x32 or 64-bit";
    case RUNTIME_NEWER_ARM: return "a newer ARM architecture version";
    case RUNTIME_MISMATCH:
    case RUNTIME_MATCH:
      return NULL;
  }

  return NULL;
}

// The tier of an ARM architecture version, or 0 for no version, as for a bare
// "arm". The runtime's C code tests the ARMV5 and ARMV6 tiers that
// src/common/platform.h defines, so v6 and later compile the same runtime code
// and count as one tier. If runtime code starts to test ARMV7,
// PLATFORM_IS_ARMHF_WITHOUT_NEON or a higher tier, raise this cap to it and
// change the runtime-bitcode paragraph in BUILD.md, or ponyc merges runtime
// code that the program's CPU can't run.
static unsigned arm_tier(unsigned version)
{
  return (version > 6) ? 6 : version;
}

// The architecture version an ARM arch name gives, or 0. A trailing "l", as in
// uname's armv6l or armv5tel, names little-endian, which LLVM's parser only
// knows for v7l and v8l.
static unsigned arm_arch_version(StringRef arch)
{
  unsigned version = ARM::parseArchVersion(arch);

  if((version == 0) && arch.ends_with("l"))
    version = ARM::parseArchVersion(arch.drop_back());

  return version;
}

// The ARM architecture tier a program for the target is compiled for: the
// CPU's when LLVM knows the CPU, otherwise the triple's.
static unsigned program_arm_tier(const Triple& target, const char* cpu)
{
  if((cpu != NULL) && (cpu[0] != '\0'))
  {
    ARM::ArchKind kind = ARM::parseCPUArch(cpu);

    if(kind != ARM::ArchKind::INVALID)
      return arm_tier(arm_arch_version(ARM::getArchName(kind)));
  }

  return arm_tier(arm_arch_version(target.getArchName()));
}

runtime_match_t target_runtime_match(const char* runtime, const char* target,
  const char* cpu, bool target_is_musl)
{
  Triple r(Triple::normalize(runtime));
  Triple t(Triple::normalize(target));

  if(arch_family(r.getArch()) != arch_family(t.getArch()))
    return RUNTIME_MISMATCH;

  if(r.isMacOSX() || t.isMacOSX())
  {
    if(!r.isMacOSX() || !t.isMacOSX())
      return RUNTIME_MISMATCH;

    // getMacOSXVersion reports 10.4 for a triple with no version, so only
    // compare versions that both triples state.
    if((r.getOSVersion().getMajor() == 0) ||
      (t.getOSVersion().getMajor() == 0))
      return RUNTIME_MATCH;

    VersionTuple runtime_version;
    VersionTuple target_version;

    if(!r.getMacOSXVersion(runtime_version) ||
      !t.getMacOSXVersion(target_version))
      return RUNTIME_MISMATCH;

    return (runtime_version <= target_version)
      ? RUNTIME_MATCH : RUNTIME_MISMATCH;
  }

  if(r.getOS() != t.getOS())
    return RUNTIME_MISMATCH;

  // clang compiles a runtime whose triple gives no ARM float ABI for
  // soft float, so that triple is soft-float here.
  runtime_match_t abi = abi_difference(r, t, target_is_musl, false);

  if(abi != RUNTIME_MATCH)
    return abi;

  if(r.isARM() || r.isThumb())
  {
    // Code for an older ARM architecture tier runs on a newer one, not the
    // other way round. A bare "arm" names no version, and isn't checked.
    unsigned runtime_tier = arm_tier(arm_arch_version(r.getArchName()));
    unsigned program_tier = program_arm_tier(t, cpu);

    if((runtime_tier > 0) && (program_tier > 0) &&
      (runtime_tier > program_tier))
      return RUNTIME_NEWER_ARM;
  }

  return RUNTIME_MATCH;
}

bool target_is_linux(char* t)
{
  Triple triple = Triple(t);

  return triple.isOSLinux();
}

bool target_is_bsd(char* t)
{
  Triple triple = Triple(t);

  return triple.isOSDragonFly() || triple.isOSFreeBSD() || triple.isOSOpenBSD();
}

bool target_is_freebsd(char* t)
{
  Triple triple = Triple(t);

  return triple.isOSFreeBSD();
}

bool target_is_dragonfly(char* t)
{
  Triple triple = Triple(t);

  return triple.isOSDragonFly();
}

bool target_is_openbsd(char* t)
{
  Triple triple = Triple(t);

  return triple.isOSOpenBSD();
}

// Whether the system stops a program when an indirect jump or call lands on an
// instruction other than endbr64. The linker makes a PLT with endbr64 only if
// every object file is marked as supporting this.
bool target_enforces_branch_tracking(char* t)
{
  Triple triple = Triple(t);

  return triple.isOSOpenBSD() && (triple.getArch() == Triple::x86_64);
}

// Makes LLVM put an endbr64 where an indirect jump can land, and mark the
// module's object file for it. clang's -fcf-protection=branch adds the same
// flag.
void add_branch_tracking_flag(LLVMModuleRef module)
{
  // The flag can be there with the value 0. LLVM sets that if it links a module
  // that has the flag, such as the runtime's, into one that doesn't.
  unwrap(module)->setModuleFlag(Module::Min, "cf-protection-branch", 1u);
}

bool target_is_macosx(char* t)
{
  Triple triple = Triple(t);

  return triple.isMacOSX();
}

bool target_is_windows(char* t)
{
  Triple triple = Triple(t);

  return triple.isOSWindows();
}

const char* target_constant_section(char* t)
{
  Triple triple = Triple(t);

  switch(triple.getObjectFormat())
  {
    case Triple::ELF:
      return PONY_ELF_CONST_SECTION;

    case Triple::MachO:
      return PONY_MACHO_SEGMENT "," PONY_MACHO_CONST_SECTION;

    case Triple::COFF:
      return PONY_COFF_CONST_SECTION;

    default:
      return NULL;
  }
}

const char* target_descriptor_section(char* t)
{
  Triple triple = Triple(t);

  switch(triple.getObjectFormat())
  {
    case Triple::ELF:
      return PONY_ELF_DESC_SECTION;

    case Triple::MachO:
      return PONY_MACHO_SEGMENT "," PONY_MACHO_DESC_SECTION;

    case Triple::COFF:
      return PONY_COFF_DESC_SECTION;

    default:
      return NULL;
  }
}

bool target_is_posix(char* t)
{
  Triple triple = Triple(t);

  return triple.isMacOSX() || triple.isOSFreeBSD() || triple.isOSLinux()
    || triple.isOSDragonFly() || triple.isOSOpenBSD();
}

bool target_is_x86(char* t)
{
  Triple triple = Triple(t);

  std::string s = Triple::getArchTypePrefix(triple.getArch()).str();
  const char* arch = s.c_str();

  return !strcmp("x86", arch);
}

bool target_is_arm(char* t)
{
  Triple triple = Triple(t);

  std::string s = Triple::getArchTypePrefix(triple.getArch()).str();
  const char* arch = s.c_str();

  return (!strcmp("arm", arch) || !strcmp("aarch64", arch));
}

bool target_is_arm32(char* t)
{
  Triple triple = Triple(t);
  std::string s = Triple::getArchTypePrefix(triple.getArch()).str();
  const char* arch = s.c_str();
  return !strcmp("arm", arch) && target_is_ilp32(t);
}

bool target_is_riscv(char* t)
{
  return Triple(t).isRISCV();
}

// This function is used to safeguard against potential oversights on the size
// of Bool on any future port to PPC32.
// We do not currently support compilation to PPC. It could work, but no
// guarantees.
bool target_is_ppc(char* t)
{
  Triple triple = Triple(t);

  std::string s = Triple::getArchTypePrefix(triple.getArch()).str();
  const char* arch = s.c_str();

  return !strcmp("ppc", arch);
}

bool target_is_lp64(char* t)
{
  Triple triple = Triple(t);

  return triple.isArch64Bit() && !triple.isOSWindows();
}

bool target_is_llp64(char* t)
{
  Triple triple = Triple(t);

  return triple.isArch64Bit() && triple.isOSWindows();
}

bool target_is_ilp32(char* t)
{
  Triple triple = Triple(t);

  return triple.isArch32Bit();
}

bool target_is_native128(char* t)
{
  Triple triple = Triple(t);

  return !triple.isArch32Bit() && !triple.isKnownWindowsMSVCEnvironment();
}

bool target_is_bigendian(char* t)
{
  Triple triple = Triple(t);

  return !triple.isLittleEndian();
}

bool target_is_littleendian(char* t)
{
  Triple triple = Triple(t);

  return triple.isLittleEndian();
}

bool is_cross_target(const char* target_triple, const char* host_triple)
{
  Triple target(Triple::normalize(target_triple));
  Triple host(Triple::normalize(host_triple));

  if(target.getArch() != host.getArch())
    return true;

  // A triple names macOS as "darwin" or "macosx". They are different
  // Triple::OSType values but one platform.
  if(target.isMacOSX() && host.isMacOSX())
    return false;

  return target.getOS() != host.getOS()
    || target.getEnvironment() != host.getEnvironment();
}

bool is_cross_build(const char* target_triple, bool user_triple,
  const char* own_runtime_triple, const char* default_triple)
{
  // A default target is on the platform of LLVM's default triple, so compare
  // it with that. LLVM's default names glibc on most musl hosts, so compare a
  // --triple target with the recorded runtime triple, which has to name the
  // runtime's C library. cmake/RuntimeTriple.cmake adds it to a triple the
  // compiler reports without one.
  bool own_is_host = user_triple && (own_runtime_triple != NULL) &&
    (own_runtime_triple[0] != '\0');

  return is_cross_target(target_triple,
    own_is_host ? own_runtime_triple : default_triple);
}

bool is_cross_compiling(pass_opt_t* opt)
{
  char* default_triple = LLVMGetDefaultTargetTriple();
  bool cross = is_cross_build(opt->triple, opt->user_triple,
    ponyc_own_runtime_triple(), default_triple);
  LLVMDisposeMessage(default_triple);
  return cross;
}

bool links_build_machine_libs(pass_opt_t* opt)
{
  bool sysroot = (opt->sysroot != NULL) && (opt->sysroot[0] != '\0');
  return !is_cross_compiling(opt) &&
    (!sysroot || target_is_macosx(opt->triple));
}

// The architecture component of a Debian multiarch tuple. LLVM reports 32-bit
// little-endian ARM as the raw triple arch ("armv7l", "armv6", etc.), but
// Debian/Ubuntu/Raspbian multiarch directories (/usr/lib/<tuple>) and GNU
// cross-toolchain triples normalize all of them to "arm"; the EABI float
// variant is in the environment (gnueabihf vs gnueabi), not the arch.
// 32-bit x86 is "i386" in a multiarch tuple whichever i*86 the triple names:
// Debian i386 has /usr/lib/i386-linux-gnu and no /usr/lib/i686-linux-gnu.
static std::string gnu_multiarch_arch(const Triple& triple)
{
  switch(triple.getArch())
  {
    case Triple::arm:
    case Triple::thumb:
      return "arm";
    case Triple::x86:
      return "i386";
    default:
      return std::string(triple.getArchName());
  }
}

// The architecture component of the directory name a cross toolchain
// installs under. For 32-bit x86 it is the i*86 the triple names; otherwise
// it is the multiarch one.
static std::string gnu_toolchain_arch(const Triple& triple)
{
  if(triple.getArch() == Triple::x86)
    return std::string(triple.getArchName());

  return gnu_multiarch_arch(triple);
}

const char* target_dynamic_linker(pass_opt_t* opt, bool is_musl)
{
  // FreeBSD uses a single rtld for all architectures.
  if(target_is_freebsd(opt->triple))
    return "/libexec/ld-elf.so.1";

  // DragonFly's base binaries name /libexec/ld-elf.so.2 in INTERP.
  // /usr/libexec/ld-elf.so.2 is a symlink and works, but /libexec/ is the
  // convention.
  if(target_is_dragonfly(opt->triple))
    return "/libexec/ld-elf.so.2";

  // OpenBSD has a single rtld for all architectures. /libexec/ld.so doesn't
  // exist on OpenBSD; base binaries name /usr/libexec/ld.so in INTERP.
  if(target_is_openbsd(opt->triple))
    return "/usr/libexec/ld.so";

  if(!target_is_linux(opt->triple))
    return NULL;

  Triple triple(opt->triple);

  switch(triple.getArch())
  {
    case Triple::x86_64:
      return is_musl ? "/lib/ld-musl-x86_64.so.1"
                     : "/lib64/ld-linux-x86-64.so.2";
    case Triple::aarch64:
      return is_musl ? "/lib/ld-musl-aarch64.so.1"
                     : "/lib/ld-linux-aarch64.so.1";
    case Triple::x86:
      return is_musl ? "/lib/ld-musl-i386.so.1"
                     : "/lib/ld-linux.so.2";
    case Triple::riscv64:
      return is_musl ? "/lib/ld-musl-riscv64.so.1"
                     : "/lib/ld-linux-riscv64-lp64d.so.1";
    case Triple::arm:
    case Triple::thumb:
    {
      Triple::EnvironmentType env = triple.getEnvironment();
      bool is_hf = (env == Triple::MuslEABIHF) || (env == Triple::GNUEABIHF);
      if(is_musl)
      {
        return is_hf ? "/lib/ld-musl-armhf.so.1"
                     : "/lib/ld-musl-arm.so.1";
      }
      return is_hf ? "/lib/ld-linux-armhf.so.3"
                   : "/lib/ld-linux.so.3";
    }
    default: return NULL;
  }
}

static const char* path_file_name(const char* path)
{
  const char* slash = strrchr(path, '/');
  return (slash != NULL) ? slash + 1 : path;
}

const char* triple_dynamic_linker(pass_opt_t* opt)
{
  // A cross build always has an explicit triple, and the triple names the
  // target's C library.
  return target_dynamic_linker(opt, Triple(opt->triple).isMusl());
}

bool nixenv_probe_target(pass_opt_t* opt, nixenv_t* nix)
{
  if(!nixenv_probe(nix, opt->strtab))
    return false;

  if(links_build_machine_libs(opt))
    return true;

  if(!is_cross_compiling(opt))
  {
    memset(nix, 0, sizeof(nixenv_t));
    return false;
  }

  const char* target_loader = triple_dynamic_linker(opt);

  if((nix->dynamic_linker != NULL) && (target_loader != NULL)
    && (strcmp(path_file_name(nix->dynamic_linker),
      path_file_name(target_loader)) == 0))
    return true;

  memset(nix, 0, sizeof(nixenv_t));
  return false;
}

static const char* arch_os_environment(pass_opt_t* opt, const Triple& triple,
  const std::string& arch)
{
  std::string result = arch + "-"
    + std::string(triple.getOSName()) + "-"
    + std::string(triple.getEnvironmentName());
  return stringtab(opt->strtab, result.c_str());
}

const char* system_triple(pass_opt_t* opt)
{
  Triple triple(opt->triple);
  return arch_os_environment(opt, triple, gnu_multiarch_arch(triple));
}

const char* cross_toolchain_triple(pass_opt_t* opt)
{
  Triple triple(opt->triple);
  return arch_os_environment(opt, triple, gnu_toolchain_arch(triple));
}
