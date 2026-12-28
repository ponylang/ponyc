#include "noalloc_check.h"
#include "gc_calls.h"
#include "noalloc_records.h"
#include "../common/call_targets.h"
#include "../common/lto_attributes.h"
#include "../common/lto_metadata.h"
#include "../common/runtime_names.h"

#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/MapVector.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SetVector.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/StringMap.h>
#include <llvm/ADT/StringSet.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DiagnosticInfo.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Module.h>
#include <llvm/Transforms/IPO/GlobalDCE.h>
#include <llvm/Transforms/Utils/Cloning.h>
#include <llvm/Transforms/Utils/ModuleUtils.h>

using namespace llvm;
using pony::NoAllocCall;

namespace {

// Runtime functions that codegen calls in code that doesn't allocate.
// KeepNoAllocCalls lets LTO inline them, so the list also needs the functions
// that they call, such as ponyint_pagemap_get_chunk. ponyint_gc_native_store
// and ponyint_gc_native_alias can set an actor flag, and ponyint_assert_fail
// runs only when a runtime assertion fails, before the program aborts.
// can_allocate in gc_calls.cc keeps a shorter list because its rule also counts
// memory writes, such as the flag.
static const char* const codegen_non_alloc_names[] = {
  "pony_ctx",
  "ponyint_assert_fail",
  PONY_GC_NATIVE_STORE_NAME,
  "ponyint_gc_native_alias",
  "ponyint_pagemap_get_chunk",
};

// Other C functions that a \noalloc\ method can reach. A name belongs here only
// if the function can't allocate, on the Pony heap or with malloc, on any
// platform.
static const char* const non_alloc_names[] = {
  // The runtime.
  "pony_active_schedulers",
  "pony_actor_set_pinned",
  "pony_actor_stats",
  "pony_actor_unset_pinned",
  "pony_exitcode",
  "pony_get_exitcode",
  "pony_min_schedulers",
  "pony_os_eexist",
  "pony_os_getaddr",
  "pony_os_ipv4",
  "pony_os_ipv6",
  "pony_os_nextaddr",
  "pony_os_pack_multicast_loop",
  "pony_os_pack_multicast_ttl",
  "pony_os_sockopt_level",
  "pony_os_sockopt_option",
  "pony_os_stderr",
  "pony_os_stdout",
  "pony_os_writev_max",
  "pony_sched_index",
  "pony_scheduler_index",
  "pony_scheduler_stats",
  "pony_scheduler_yield",
  "pony_schedulers",
  "pony_triggergc",
  "ponyint_address_length",
  "ponyint_at_fdcwd",
  "ponyint_at_removedir",
  "ponyint_hash_block",
  "ponyint_hash_block64",
  "ponyint_o_cloexec",
  "ponyint_o_creat",
  "ponyint_o_directory",
  "ponyint_o_nofollow",
  "ponyint_o_nonblock",
  "ponyint_o_rdonly",
  "ponyint_o_rdwr",
  "ponyint_o_trunc",
  "ponyint_wnohang",

  // Memory. LLVM can also make a call to one of these from Pony code, and it
  // turns some calls to memcmp into calls to bcmp.
  "bcmp",
  "memchr",
  "memcmp",
  "memcpy",
  "memmove",
  "memset",
  "memset_pattern16",
  "strlen",
  "wcslen",

  // Math functions that the number types in builtin use.
  "acos", "acosf", "acosh", "acoshf",
  "asin", "asinf", "asinh", "asinhf",
  "atan", "atan2", "atan2f", "atanf", "atanh", "atanhf",
  "cbrt", "cbrtf",
  "cosh", "coshf",
  "frexp",
  "ldexp", "ldexpf",
  "logb", "logbf",
  "scalbnf",
  "sinh", "sinhf",
  "tan", "tanf", "tanh", "tanhf",
};

// A sanitizer build of ponyc instruments the runtime bitcode, so runtime code
// calls the sanitizers' own functions. None of them allocates on the Pony heap.
static const char* const sanitizer_prefixes[] = {
  "__asan_",
  "__tsan_",
  "__ubsan_",
};

static bool is_codegen_non_alloc_function(StringRef name)
{
  return is_contained(codegen_non_alloc_names, name);
}

static bool is_non_alloc_function(StringRef name)
{
  if(is_codegen_non_alloc_function(name) || is_contained(non_alloc_names, name))
    return true;

  for(const char* prefix : sanitizer_prefixes)
  {
    if(name.starts_with(prefix))
      return true;
  }

  return false;
}

// The function that a direct call calls, or nullptr for an indirect call. LLVM
// merges functions that differ only in types with the same representation, such
// as a pointer and an integer of the same size. Then the type of the call can
// differ from the type of the function, and getCalledFunction returns nullptr.
static Function* called_function(const CallBase& call)
{
  return dyn_cast<Function>(call.getCalledOperand());
}

// Whether NoAllocCheck starts at this function.
static bool has_own_check(const Function& function)
{
  return !function.hasFnAttribute(PONY_ATTR_NEEDS_FFI) &&
    (function.hasFnAttribute(PONY_ATTR_NOALLOC) ||
    function.hasFnAttribute(PONY_ATTR_VIRTUAL_TARGET));
}

// Whether each function that the call can run has a check of its own, or needs
// none.
static bool is_checked_call(const CallBase& call)
{
  return call.hasFnAttr(PONY_ATTR_NOALLOC) ||
    call.hasFnAttr(PONY_ATTR_RECORDED_CALL);
}

// Whether the check can skip a call for which is_checked_call is true. `callee`
// is what LTO found out that it runs, or nullptr. In a ThinLTO link, that can
// be the copy that make_local made of a virtual target, or one that
// replace_target replaced. These have no check of their own.
static bool can_skip_call(const Function* callee)
{
  return (callee == nullptr) || callee->isDeclaration() ||
    !callee->hasFnAttribute(PONY_ATTR_GENERATED) ||
    callee->hasFnAttribute(PONY_ATTR_NEEDS_FFI) || has_own_check(*callee);
}

// Whether this module defines the function, which leaves out an imported copy,
// and the function has a check only because a recorded call could run it before
// LTO.
static bool is_only_virtual_target(const Function* function)
{
  return (function != nullptr) && !function->isDeclarationForLinker() &&
    has_own_check(*function) && !function->hasFnAttribute(PONY_ATTR_NOALLOC);
}

// Whether noalloc_errors has to look at a call that can_skip_call skips.
static bool needs_record(const Function* callee)
{
  return (callee == nullptr) || !(callee->hasFnAttribute(PONY_ATTR_NOALLOC) ||
    callee->hasFnAttribute(PONY_ATTR_NEEDS_FFI));
}

// The name that a function had before the link.
static std::string symbol_of(const Function& function)
{
  Attribute symbol = function.getFnAttribute(PONY_ATTR_VIRTUAL_TARGET);

  if(symbol.isValid())
    return symbol.getValueAsString().str();

  // ThinLTO adds a suffix to a local function that another module uses.
  return function.getName().rsplit(".llvm.").first.str();
}

static const char* user_facing_name(StringRef name)
{
  if(name == "pony_alloc_msg")
    return "a message send";

  if(name == "pony_create")
    return "an actor creation";

  return "a heap allocation";
}

struct VirtualTarget
{
  Function* function;
  // The name that codegen gave the function.
  StringRef name;
};

// The functions that each virtual call can run and that the check has to look
// into, by the name in the call's PONY_ATTR_VIRTUAL_CALL.
typedef StringMap<SmallVector<VirtualTarget, 8>> virtual_targets_t;

static virtual_targets_t find_virtual_targets(Module& module)
{
  virtual_targets_t targets;

  for(GlobalVariable& global : module.globals())
  {
    MDNode* node = global.getMetadata(PONY_MD_VIRTUAL_TARGETS);

    if((node == nullptr) || !global.hasInitializer())
      continue;

    auto& list = targets[cast<MDString>(node->getOperand(0))->getString()];

    for(Use& use : global.getInitializer()->operands())
    {
      auto* name = cast<MDString>(node->getOperand(use.getOperandNo() + 1));
      list.push_back({cast<Function>(use.get()), name->getString()});
    }
  }

  return targets;
}

struct AllocInfo
{
  CallBase* call;
  const char* description;
  // The name of the function that a virtual call can run and that has the
  // allocation. Empty if no virtual call is on the way to it.
  StringRef target;
  // Whether a default argument runs on the way to it.
  bool in_default;
};

// The calls in a function that passed the check.
struct FunctionCalls
{
  SmallVector<NoAllocCall, 2> recorded;
  // The functions that the check looked into.
  SmallVector<Function*, 4> functions;
};

struct CacheEntry
{
  enum Status { NoAlloc, Allocates, Checking };

  Status status;
  AllocInfo found;
};

// Finds something in F, or in what it calls, that a \noalloc\ method can't do.
class Checker
{
public:
  // With `into_targets`, it also follows a recorded call if LTO found out what
  // the call runs, and is_only_virtual_target is true for that function. Then
  // recorded_calls has the calls that the function makes instead of that call.
  explicit Checker(Module& module, bool into_targets = false) :
    targets(find_virtual_targets(module)), into_targets(into_targets) {}

  bool check(Function& F, AllocInfo& found);

  // The calls with PONY_ATTR_RECORDED_CALL that F can reach without going
  // through another such call that `check` didn't follow. Only valid after
  // `check` returned false for F.
  std::vector<NoAllocCall> recorded_calls(Function& F) const;

private:
  virtual_targets_t targets;
  bool into_targets;
  DenseMap<Function*, CacheEntry> cache;
  SmallVector<Function*, 16> passed;
  DenseMap<const Function*, FunctionCalls> calls;

  bool check_function(Function& F, AllocInfo& found);
  bool check_call(CallBase& call, FunctionCalls& out, AllocInfo& found);
  bool check_virtual_call(CallBase& call, StringRef name, AllocInfo& found);
};

bool Checker::check(Function& F, AllocInfo& found)
{
  passed.clear();

  if(!check_function(F, found))
    return false;

  // In a recursive cycle, a function passes if the rest of the cycle does. The
  // rest can be what failed.
  for(Function* function : passed)
    cache.erase(function);

  return true;
}

std::vector<NoAllocCall> Checker::recorded_calls(Function& F) const
{
  std::vector<NoAllocCall> result;
  SmallVector<std::pair<const Function*, bool>, 16> work = {{&F, false}};
  SmallPtrSet<const Function*, 16> seen = {&F};
  StringSet<> seen_calls;

  while(!work.empty())
  {
    auto [function, in_default] = work.pop_back_val();
    in_default |= function->hasFnAttribute(PONY_ATTR_FILLS_DEFAULTS);
    auto it = calls.find(function);

    if(it == calls.end())
      continue;

    for(const NoAllocCall& call : it->second.recorded)
    {
      if(seen_calls.insert(call.list + " " + call.callee).second)
        result.push_back({call.list, call.callee, in_default});
    }

    for(Function* callee : it->second.functions)
    {
      if(seen.insert(callee).second)
        work.push_back({callee, in_default});
    }
  }

  return result;
}

bool Checker::check_function(Function& F, AllocInfo& found)
{
  auto it = cache.find(&F);

  if(it != cache.end())
  {
    if(it->second.status != CacheEntry::Allocates)
      return false;

    found = it->second.found;
    return true;
  }

  cache[&F] = {CacheEntry::Checking, {}};
  FunctionCalls out;

  for(Instruction& inst : instructions(F))
  {
    auto* call = dyn_cast<CallBase>(&inst);

    if((call == nullptr) || !check_call(*call, out, found))
      continue;

    if(F.hasFnAttribute(PONY_ATTR_FILLS_DEFAULTS))
      found.in_default = true;

    cache[&F] = {CacheEntry::Allocates, found};
    return true;
  }

  cache[&F] = {CacheEntry::NoAlloc, {}};
  calls[&F] = std::move(out);
  passed.push_back(&F);
  return false;
}

bool Checker::check_call(CallBase& call, FunctionCalls& out,
  AllocInfo& found)
{
  Function* callee = called_function(call);

  if(call.hasFnAttr(PONY_ATTR_NEEDS_FFI))
    return false;

  if(is_checked_call(call) && can_skip_call(callee) &&
    !(into_targets && is_only_virtual_target(callee)))
  {
    Attribute list = call.getFnAttr(PONY_ATTR_RECORDED_CALL);

    if(list.isValid() && needs_record(callee))
      out.recorded.push_back({list.getValueAsString().str(),
        (callee != nullptr) ? symbol_of(*callee) : std::string(), false});

    return false;
  }

  if(callee == nullptr)
  {
    Attribute attr = call.getFnAttr(PONY_ATTR_VIRTUAL_CALL);

    if(attr.isValid())
      return check_virtual_call(call, attr.getValueAsString(), found);

    found = {&call, "an indirect call (bare lambda)", {}, false};
    return true;
  }

  if(pony::isAllocationFunction(callee))
  {
    found = {&call, user_facing_name(callee->getName()), {}, false};
    return true;
  }

  if(is_non_alloc_function(callee->getName()) || callee->isIntrinsic())
    return false;

  // A C function. With ThinLTO, a declaration can also be a Pony function of
  // another package that ThinLTO couldn't import. The check can't tell.
  if(callee->isDeclaration() || !callee->hasFnAttribute(PONY_ATTR_GENERATED))
  {
    found = {&call, "an FFI call", {}, false};
    return true;
  }

  out.functions.push_back(callee);
  return check_function(*callee, found);
}

bool Checker::check_virtual_call(CallBase& call, StringRef name,
  AllocInfo& found)
{
  auto it = targets.find(name);

  if(it == targets.end())
  {
    found = {&call, "a virtual call that can allocate", {}, false};
    return true;
  }

  for(VirtualTarget& target : it->second)
  {
    if(target.function->isDeclaration())
    {
      found = {&call, "a virtual call that can allocate", {}, false};
      return true;
    }

    if(check_function(*target.function, found))
    {
      // The one that the \noalloc\ method's own code calls.
      found.target = target.name;
      return true;
    }
  }

  return false;
}

} // anonymous namespace

namespace pony {

// Replaces every use of `from` with `to`, except in the direct calls of `from`.
static void replace_address(Function& from, Function& to)
{
  from.replaceUsesWithIf(&to, [](Use& use) {
    auto* call = dyn_cast<CallBase>(use.getUser());
    return (call == nullptr) || !call->isCallee(&use);
  });
}

// Makes an imported function local to this module, which keeps its body.
static void make_local(Function& function)
{
  // The module that defines the function checks it as a virtual target.
  function.removeFnAttr(PONY_ATTR_VIRTUAL_TARGET);

  // The address of an ordinary method doesn't matter. If LTO finds out later
  // that a call through a vtable calls this method, it still finds the body.
  if(function.hasGlobalUnnamedAddr())
  {
    function.setLinkage(GlobalValue::InternalLinkage);
    return;
  }

  // C code can compare the address of a bare method. So the calls in this
  // module call a copy, and every other use still gets the address of the
  // original.
  std::string name = function.getName().str();
  function.setName(name + ".noalloc_copy");
  function.setLinkage(GlobalValue::InternalLinkage);

  Function* original = Function::Create(function.getFunctionType(),
    GlobalValue::ExternalLinkage, function.getAddressSpace(), name,
    function.getParent());
  original->setCallingConv(function.getCallingConv());
  original->setAttributes(function.getAttributes());
  original->setUnnamedAddr(function.getUnnamedAddr());

  replace_address(function, *original);
}

// The \noalloc\ functions that LTO must not inline where nothing checks the
// result, and the other functions on the way to a call that can run one.
struct CallsToKeep
{
  SmallPtrSet<Function*, 8> functions;
  SmallPtrSet<Function*, 16> on_the_way;

  bool can_run_any(const CallBase& call) const;
};

// Whether an indirect call can run a \noalloc\ function. Codegen says so for a
// call through a vtable. It marks a call to a bare function with none of these.
static bool can_run_noalloc(const CallBase& call)
{
  return call.isIndirectCall() &&
    (call.hasFnAttr(PONY_ATTR_CAN_RUN_NOALLOC) ||
    !(call.hasFnAttr(PONY_ATTR_VIRTUAL_CALL) || is_checked_call(call)));
}

// Whether LTO can find out in this module that a call of this type runs
// `target`.
static bool can_find_target(FunctionType* type, Function* target)
{
  return target->hasAddressTaken() && pony::can_be_target(type,
    target->getFunctionType(), target->getParent()->getDataLayout());
}

bool CallsToKeep::can_run_any(const CallBase& call) const
{
  if(Function* callee = called_function(call))
    return functions.contains(callee);

  return can_run_noalloc(call) && any_of(functions, [&](Function* target) {
    return can_find_target(call.getFunctionType(), target); });
}

// The module of a \noalloc\ function checks it, with what LTO finds out about
// the functions that it calls there. Inlined into another module, it can call
// other versions of them, and need an allocation that the check didn't see.
//
// The same goes for a \noalloc\ function of this module that makes a recorded
// call. LTO can find out that the call runs a local copy, and the check looks
// at that. If the call is inlined into another function before that, it runs
// the original.
//
// Keep each \noalloc\ function that can run one of these too, because it can
// have its code inlined.
static CallsToKeep find_calls_to_keep(Module& module)
{
  DenseMap<Function*, SmallSetVector<Function*, 4>> callers;
  MapVector<FunctionType*, SmallSetVector<Function*, 4>> indirect_callers;
  SmallSetVector<Function*, 16> work;

  for(Function& function : module)
  {
    if(!function.hasFnAttribute(PONY_ATTR_GENERATED))
      continue;

    for(Instruction& inst : instructions(function))
    {
      auto* call = dyn_cast<CallBase>(&inst);

      if(call == nullptr)
        continue;

      if(call->hasFnAttr(PONY_ATTR_RECORDED_CALL))
        work.insert(&function);

      if(Function* callee = called_function(*call))
        callers[callee].insert(&function);
      else if(can_run_noalloc(*call))
        indirect_callers[call->getFunctionType()].insert(&function);
    }
  }

  CallsToKeep result;
  SmallPtrSet<Function*, 16> seen(work.begin(), work.end());

  while(!work.empty())
  {
    Function* function = work.pop_back_val();

    if(function->hasFnAttribute(PONY_ATTR_NOALLOC))
    {
      result.functions.insert(function);
      continue;
    }

    for(Function* caller : callers.lookup(function))
    {
      if(seen.insert(caller).second)
        work.insert(caller);
    }
  }

  Checker checker(module);

  for(Function& function : module)
  {
    AllocInfo found = {};

    if(function.hasAvailableExternallyLinkage() &&
      function.hasFnAttribute(PONY_ATTR_NOALLOC) &&
      checker.check(function, found))
      result.functions.insert(&function);
  }

  work.insert(result.functions.begin(), result.functions.end());

  auto add = [&](Function* caller)
  {
    bool is_noalloc = caller->hasFnAttribute(PONY_ATTR_NOALLOC);

    if((is_noalloc ? result.functions.insert(caller).second :
      result.on_the_way.insert(caller).second))
      work.insert(caller);
  };

  while(!work.empty())
  {
    Function* function = work.pop_back_val();

    for(Function* caller : callers.lookup(function))
      add(caller);

    if(!function->hasFnAttribute(PONY_ATTR_NOALLOC))
      continue;

    for(auto& [type, functions] : indirect_callers)
    {
      if(can_find_target(type, function))
        for_each(functions, add);
    }
  }

  return result;
}

static Function* clone_local(Function* function, const Twine& suffix)
{
  ValueToValueMapTy values;
  Function* clone = CloneFunction(function, values);
  clone->setName(function->getName() + suffix);
  clone->setLinkage(GlobalValue::InternalLinkage);
  clone->removeFnAttr(PONY_ATTR_VIRTUAL_TARGET);
  return clone;
}

// Marks the calls that `to_keep` is about noinline, except in \noalloc\
// functions. They call copies of the other functions on the way. Any other
// function can run without a check. That includes one with
// PONY_ATTR_VIRTUAL_TARGET: its check only matters if a recorded call that can
// run it is left.
//
// A function with that attribute can need the inlining to be free of
// allocations. So it also gets a version where the calls can be inlined, as in
// a \noalloc\ function. use_noalloc_versions decides which of the two
// virtual calls run.
static bool keep_calls(Module& module, const CallsToKeep& to_keep)
{
  DenseMap<Function*, Function*> copies;
  SmallPtrSet<Function*, 32> checked;
  SmallVector<Function*, 16> work;
  SmallVector<Function*, 4> targets;

  for(Function& function : module)
  {
    if(!function.isDeclaration() && function.hasFnAttribute(PONY_ATTR_NOALLOC))
      work.push_back(&function);
    else if(is_only_virtual_target(&function) &&
      to_keep.on_the_way.contains(&function))
      targets.push_back(&function);
  }

  SmallVector<GlobalValue*, 4> versions;

  for(Function* target : targets)
  {
    Function* version = clone_local(target, ".noalloc_version");
    version->setMetadata(PONY_MD_NOALLOC_VERSION,
      MDNode::get(module.getContext(), ValueAsMetadata::get(target)));
    versions.push_back(version);
    work.push_back(version);
  }

  // Nothing calls them, so LTO would delete them.
  if(!versions.empty())
    appendToCompilerUsed(module, versions);

  while(!work.empty())
  {
    Function* function = work.pop_back_val();
    checked.insert(function);

    for(Instruction& inst : instructions(*function))
    {
      auto* call = dyn_cast<CallBase>(&inst);
      Function* callee = (call != nullptr) ? called_function(*call) : nullptr;

      if((callee == nullptr) || !to_keep.on_the_way.contains(callee))
        continue;

      Function*& copy = copies[callee];

      if(copy == nullptr)
      {
        copy = clone_local(callee, ".noalloc_copy");
        work.push_back(copy);
      }

      call->setCalledOperand(copy);
    }
  }

  bool changed = !copies.empty() || !versions.empty();

  for(Function& function : module)
  {
    if(checked.contains(&function))
      continue;

    for(Instruction& inst : instructions(function))
    {
      auto* call = dyn_cast<CallBase>(&inst);

      if((call != nullptr) && !call->isNoInline() &&
        to_keep.can_run_any(*call))
      {
        call->removeFnAttr(Attribute::AlwaysInline);
        call->setIsNoInline();
        changed = true;
      }
    }
  }

  return changed;
}

// Keeps LTO from inlining a \noalloc\ function of this module before it has
// optimized it, if the function can still allocate. NoAllocCheck looks at the
// optimized function. In a copy from before, the inliner can decide something
// else about the functions that it calls, and an allocation can stay.
//
// The inliner itself works from callees to callers, so it copies a function that
// already has its own callees inlined. LLVM's ThinLTO pipeline inlines each
// function with the alwaysinline attribute before that, and the full-LTO
// pipeline doesn't. The full-LTO pipeline runs HeapToStack only after it has
// inlined everything, so there the copy still has the allocation, and
// HeapToStack has to remove it from the caller too.
static bool hold_functions(Module& module)
{
  Checker checker(module);
  bool changed = false;

  for(Function& function : module)
  {
    AllocInfo found = {};

    if(function.isDeclarationForLinker() ||
      !function.hasFnAttribute(PONY_ATTR_NOALLOC) ||
      function.hasFnAttribute(Attribute::NoInline) ||
      !checker.check(function, found))
      continue;

    bool always = function.hasFnAttribute(Attribute::AlwaysInline);
    function.addFnAttr(PONY_ATTR_HELD_INLINE, always ? "alwaysinline" : "");
    function.removeFnAttr(Attribute::AlwaysInline);
    function.addFnAttr(Attribute::NoInline);
    changed = true;

    // The attribute of a call has priority over the one of the function. LLVM
    // copies the attributes of a function to the call when it merges two equal
    // functions into one that calls the other.
    for(User* user : function.users())
    {
      auto* call = dyn_cast<CallBase>(user);

      if((call != nullptr) && (called_function(*call) == &function))
        call->removeFnAttr(Attribute::AlwaysInline);
    }
  }

  return changed;
}

PreservedAnalyses ReleaseNoAllocFunctions::run(LazyCallGraph::SCC &C,
  CGSCCAnalysisManager &, LazyCallGraph &, CGSCCUpdateResult &)
{
  bool changed = false;

  for(LazyCallGraph::Node &node : C)
  {
    Function& function = node.getFunction();
    Attribute held = function.getFnAttribute(PONY_ATTR_HELD_INLINE);

    if(!held.isValid())
      continue;

    function.removeFnAttr(Attribute::NoInline);

    if(!held.getValueAsString().empty())
      function.addFnAttr(Attribute::AlwaysInline);

    function.removeFnAttr(PONY_ATTR_HELD_INLINE);
    changed = true;
  }

  return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();
}

PreservedAnalyses KeepNoAllocCalls::run(Module &M, ModuleAnalysisManager &)
{
  SmallPtrSet<Function*, 32> seen;
  SmallPtrSet<FunctionType*, 8> types;
  SmallPtrSet<FunctionType*, 8> noalloc_types;
  SmallVector<Function*, 16> work;

  for(auto &F : M)
  {
    // An imported function is checked in its own module.
    if(!F.isDeclarationForLinker() && has_own_check(F) &&
      seen.insert(&F).second)
      work.push_back(&F);
  }

  bool changed = false;
  virtual_targets_t targets = find_virtual_targets(M);

  while(!work.empty())
  {
    Function *F = work.pop_back_val();

    for(auto &I : instructions(*F))
    {
      auto *CB = dyn_cast<CallBase>(&I);

      if(CB == nullptr)
        continue;

      Function *callee = called_function(*CB);

      if((callee != nullptr) && is_checked_call(*CB))
      {
        // If LTO inlines an imported \noalloc\ function, what it calls is
        // checked in this module too.
        if(!callee->isDeclaration() && seen.insert(callee).second)
          work.push_back(callee);

        continue;
      }

      if(callee == nullptr)
      {
        // LTO can still find the target. Then it can inline the target, and the
        // C functions that it calls, in one step. If is_checked_call is true,
        // each function that the call can run has its own check, has
        // PONY_ATTR_NEEDS_FFI (which carries noinline), only traps, or can't
        // allocate, so only the functions with their own check matter.
        bool noalloc = is_checked_call(*CB);

        if(!CB->isInlineAsm() && (noalloc ? noalloc_types : types).insert(
          CB->getFunctionType()).second)
        {
          for(auto &target : M)
          {
            if(!target.isDeclaration() && target.hasAddressTaken() &&
              target.hasFnAttribute(PONY_ATTR_GENERATED) &&
              (!noalloc || has_own_check(target)) &&
              can_be_target(CB->getFunctionType(), target.getFunctionType(),
                M.getDataLayout()) &&
              seen.insert(&target).second)
              work.push_back(&target);
          }
        }

        Attribute attr = CB->getFnAttr(PONY_ATTR_VIRTUAL_CALL);

        if(attr.isValid())
        {
          for(VirtualTarget& target : targets[attr.getValueAsString()])
          {
            if(seen.insert(target.function).second)
              work.push_back(target.function);
          }
        }

        continue;
      }

      if(callee->isDeclaration())
        continue;

      if(callee->hasFnAttribute(PONY_ATTR_GENERATED))
      {
        if(seen.insert(callee).second)
          work.push_back(callee);

        // ThinLTO drops the body of an imported function before NoAllocCheck
        // runs.
        if(callee->hasAvailableExternallyLinkage())
        {
          make_local(*callee);
          changed = true;
        }
      } else if(!is_codegen_non_alloc_function(callee->getName())) {
        CB->setIsNoInline();
        changed = true;
      }
    }
  }

  CallsToKeep to_keep = find_calls_to_keep(M);

  if(!to_keep.functions.empty())
    changed |= keep_calls(M, to_keep);

  if(hold)
    changed |= hold_functions(M);

  return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();
}

// The lists in PONY_MD_CALL_TARGETS.
static std::vector<NoAllocTargets> read_targets(const NamedMDNode& lists)
{
  std::vector<NoAllocTargets> result;

  for(const MDNode* node : lists.operands())
  {
    auto text = [&](unsigned i)
      { return cast<MDString>(node->getOperand(i))->getString().str(); };

    NoAllocTargets targets = {text(0), {}};

    for(unsigned i = 1; i < node->getNumOperands(); i += 2)
      targets.functions.push_back({text(i), text(i + 1)});

    result.push_back(std::move(targets));
  }

  return result;
}

// Gives the symbol of `target` to `version`, with every use of its address. The
// direct calls in this module still run `target`, because LTO may have
// optimized the callers with something that is only true for that body.
static void replace_target(Function* target, Function* version)
{
  replace_address(*target, *version);

  version->setLinkage(target->getLinkage());
  version->setVisibility(target->getVisibility());
  version->setDSOLocal(target->isDSOLocal());
  version->addFnAttr(target->getFnAttribute(PONY_ATTR_VIRTUAL_TARGET));

  std::string name = target->getName().str();
  version->takeName(target);
  target->setName(name + ".direct");
  target->setLinkage(GlobalValue::InternalLinkage);
  target->removeFnAttr(PONY_ATTR_VIRTUAL_TARGET);
}

// Uses each version that keep_calls made if it can't allocate and the original
// can. The version can have the code of a \noalloc\ function in it, and nothing
// reports an allocation there if no recorded call that can run the version is
// left. So nothing that it reaches can allocate, and this check has to be able
// to look into what each recorded call in it runs.
static bool use_noalloc_versions(Module& module, ModuleAnalysisManager& MAM)
{
  // The original of each version, or nullptr if LTO removed it.
  MapVector<Function*, Function*> versions;

  for(Function& function : module)
  {
    if(MDNode* node = function.getMetadata(PONY_MD_NOALLOC_VERSION))
    {
      auto* target = dyn_cast_or_null<ValueAsMetadata>(node->getOperand(0));
      versions[&function] = (target != nullptr) ?
        dyn_cast<Function>(target->getValue()) : nullptr;
    }
  }

  if(versions.empty())
    return false;

  // Check every version before replacing a function, because the checker caches
  // its results.
  Checker checker(module, /*into_targets=*/true);
  SmallVector<std::pair<Function*, Function*>, 4> replacements;

  for(auto [version, target] : versions)
  {
    AllocInfo found = {};
    version->setMetadata(PONY_MD_NOALLOC_VERSION, nullptr);

    // LLVM can change the parameters of an internal function if it knows all
    // calls of it.
    if(is_only_virtual_target(target) &&
      (target->getFunctionType() == version->getFunctionType()) &&
      checker.check(*target, found) && !checker.check(*version, found) &&
      checker.recorded_calls(*version).empty())
      replacements.push_back({target, version});
  }

  removeFromUsedLists(module, [&](Constant* value) {
    return versions.contains(dyn_cast<Function>(value));
  });

  for(auto [target, version] : replacements)
    replace_target(target, version);

  // A version that isn't used must not keep other functions in the program,
  // because NoAllocCheck would record them.
  GlobalDCEPass().run(module, MAM);
  return true;
}

PreservedAnalyses NoAllocCheck::run(Module &M, ModuleAnalysisManager &MAM)
{
  bool changed = use_noalloc_versions(M, MAM);
  Checker checker(M);
  std::unique_ptr<NoAllocRecord> record;

  if(NamedMDNode* lists = M.getNamedMetadata(PONY_MD_CALL_TARGETS))
  {
    record = std::make_unique<NoAllocRecord>();
    record->targets = read_targets(*lists);
    lists->eraseFromParent();
  }

  for(auto &F : M)
  {
    if(F.isDeclaration() || !has_own_check(F))
      continue;

    AllocInfo found = {};
    bool allocates = checker.check(F, found);

    if(record != nullptr)
    {
      record->functions.push_back({symbol_of(F),
        F.hasFnAttribute(PONY_ATTR_NOALLOC),
        allocates ? found.description : nullptr, found.in_default,
        allocates ? std::vector<NoAllocCall>() : checker.recorded_calls(F)});
    } else if(allocates) {
      std::string msg = noalloc_error(F.getName().str(), found.description,
        found.target.str(), found.in_default);
      Twine twine(msg);
      DiagnosticInfoGeneric diag(found.call, twine, DS_Error);
      F.getContext().diagnose(diag);
    }
  }

  if(record != nullptr)
    add_noalloc_record(std::move(record));

  // Codegen kept these functions only for this check.
  SmallPtrSet<GlobalVariable*, 4> tables;

  for(GlobalVariable &global : M.globals())
  {
    if((global.getMetadata(PONY_MD_NOALLOC_METHODS) ||
      global.getMetadata(PONY_MD_VIRTUAL_TARGETS)) && global.hasLocalLinkage())
      tables.insert(&global);
  }

  if(tables.empty())
    return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();

  removeFromUsedLists(M, [&](Constant* value) {
    return tables.contains(dyn_cast<GlobalVariable>(value));
  });

  // This also deletes the tables, and the functions that nothing else uses.
  PreservedAnalyses preserved = GlobalDCEPass().run(M, MAM);
  return changed ? PreservedAnalyses::none() : preserved;
}

} // namespace pony
