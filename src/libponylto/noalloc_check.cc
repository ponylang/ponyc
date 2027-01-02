#include "noalloc_check.h"
#include "fold_tag_tests.h"
#include "gc_calls.h"
#include "heap_to_stack.h"
#include "imported_constants.h"
#include "noalloc_records.h"
#include "../common/call_targets.h"
#include "../common/lto_attributes.h"
#include "../common/lto_metadata.h"
#include "../common/new_object_checks.h"
#include "../common/runtime_names.h"

#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/MapVector.h>
#include <llvm/ADT/PriorityWorklist.h>
#include <llvm/ADT/SCCIterator.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/STLFunctionalExtras.h>
#include <llvm/ADT/SetVector.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/StringMap.h>
#include <llvm/ADT/StringSet.h>
#include <llvm/Analysis/CallGraph.h>
#include <llvm/Analysis/ConstantFolding.h>
#include <llvm/Analysis/InlineCost.h>
#include <llvm/Analysis/ValueTracking.h>
#include <llvm/IR/Attributes.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DiagnosticInfo.h>
#include <llvm/IR/Dominators.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/ValueHandle.h>
#include <llvm/Transforms/IPO/GlobalDCE.h>
#include <llvm/Transforms/Utils/Cloning.h>
#include <llvm/Transforms/Utils/ModuleUtils.h>

#include <optional>

using namespace llvm;
using pony::NoAllocCall;

namespace {

// Runtime functions that codegen calls in code that doesn't allocate.
// KeepNoAllocCalls lets LTO inline them, so the list also needs the functions
// that they call, such as ponyint_pagemap_get_chunk. ponyint_gc_native_store
// and ponyint_gc_native_alias can set an actor flag, and ponyint_assert_fail
// runs only when a runtime assertion fails, before the program aborts.
// can_allocate in src/common/gc_call_redirect.h keeps a shorter list because
// its rule also counts memory writes, such as the flag.
static const char* const codegen_non_alloc_names[] = {
  "pony_ctx",
  "ponyint_assert_fail",
  PONY_GC_ACTOR_NAME,
  PONY_GC_HAS_STACK_NAME,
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

static bool is_codegen_non_alloc_function(const Function& fn)
{
  return is_contained(codegen_non_alloc_names, fn.getName()) ||
    fn.hasFnAttribute(PONY_ATTR_GC_ACTOR_COPY) ||
    fn.hasFnAttribute(PONY_ATTR_PONY_CTX_COPY);
}

static bool is_non_alloc_function(const Function& fn)
{
  if(is_codegen_non_alloc_function(fn) ||
    is_contained(non_alloc_names, fn.getName()))
    return true;

  StringRef name = fn.getName();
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
// be an internal copy from make_local or clone_checked_copy, or a renamed
// function from replace_target or revert_target. These have no check of their
// own.
static bool can_skip_call(const Function* callee)
{
  return (callee == nullptr) || callee->isDeclaration() ||
    !callee->hasFnAttribute(PONY_ATTR_GENERATED) ||
    callee->hasFnAttribute(PONY_ATTR_NEEDS_FFI) || has_own_check(*callee);
}

// Whether this module defines the function, which leaves out an imported copy,
// and the function is marked \noalloc\ without PONY_ATTR_NEEDS_FFI.
static bool is_local_noalloc(const Function& function)
{
  return !function.isDeclarationForLinker() &&
    !function.hasFnAttribute(PONY_ATTR_NEEDS_FFI) &&
    function.hasFnAttribute(PONY_ATTR_NOALLOC);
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

  if(module.getNamedMetadata(PONY_MD_CALL_TARGETS) != nullptr)
    return targets;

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

static const char* disallowed_callee_description(const Function& callee)
{
  if(pony::isAllocationFunction(&callee))
    return user_facing_name(callee.getName());

  if(is_non_alloc_function(callee) || callee.isIntrinsic())
    return nullptr;

  // A C function. With ThinLTO, a declaration can also be a Pony function of
  // another package that ThinLTO couldn't import. The check can't tell.
  if(callee.isDeclaration() || !callee.hasFnAttribute(PONY_ATTR_GENERATED))
    return "an FFI call";

  return nullptr;
}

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
  bool has_recorded_calls(Function& F);

private:
  virtual_targets_t targets;
  bool into_targets;
  DenseMap<Function*, CacheEntry> cache;
  SmallVector<Function*, 16> passed;
  DenseMap<const Function*, FunctionCalls> calls;
  DenseMap<const Function*, bool> has_recorded_cache;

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

bool Checker::has_recorded_calls(Function& F)
{
  auto cached = has_recorded_cache.find(&F);

  if(cached != has_recorded_cache.end())
    return cached->second;

  SmallVector<const Function*, 16> work = {&F};
  SmallPtrSet<const Function*, 16> seen = {&F};

  while(!work.empty())
  {
    const Function* function = work.pop_back_val();
    auto cached_fn = has_recorded_cache.find(function);

    if(cached_fn != has_recorded_cache.end())
    {
      if(cached_fn->second)
      {
        has_recorded_cache[&F] = true;
        return true;
      }

      continue;
    }

    auto it = calls.find(function);

    if(it == calls.end())
      continue;

    if(!it->second.recorded.empty())
    {
      has_recorded_cache[&F] = true;
      return true;
    }

    for(Function* callee : it->second.functions)
    {
      if(seen.insert(callee).second)
        work.push_back(callee);
    }
  }

  for(const Function* function : seen)
    has_recorded_cache[function] = false;

  return false;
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

// copy_exposes_caller_check and TargetReachAnalyzer mirror these call-legality
// rules; changing what NoAllocCheck accepts or records requires updating both.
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

  if(const char* desc = disallowed_callee_description(*callee))
  {
    found = {&call, desc, {}, false};
    return true;
  }

  if(is_non_alloc_function(*callee) || callee->isIntrinsic())
    return false;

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

static Function* clone_local(Function* function, const Twine& suffix)
{
  ValueToValueMapTy values;
  Function* clone = CloneFunction(function, values);
  clone->setComdat(nullptr);
  clone->setName(function->getName() + suffix);
  clone->setLinkage(GlobalValue::InternalLinkage);
  clone->removeFnAttr(PONY_ATTR_VIRTUAL_TARGET);
  return clone;
}

static void remap_self_calls(Function& clone, Function& orig)
{
  for(Instruction& inst : instructions(clone))
  {
    if(auto* call = dyn_cast<CallBase>(&inst))
    {
      if(called_function(*call) == &orig)
        call->setCalledOperand(&clone);
    }
  }
}

static Function* clone_checked_copy(Function& orig, const Twine& suffix,
  bool checked_only, SmallVectorImpl<GlobalValue*>& checked_copies)
{
  Function* copy = clone_local(&orig, suffix);
  copy->removeFnAttr(PONY_ATTR_NOALLOC);
  copy->setMetadata(PONY_MD_NOALLOC_CHECKED_COPY,
    MDNode::get(orig.getContext(), ValueAsMetadata::get(&orig)));

  if(checked_only)
    copy->addFnAttr(PONY_ATTR_CHECKED_ONLY);

  remap_self_calls(*copy, orig);
  checked_copies.push_back(copy);
  return copy;
}

static void hold_checked_target(Function& function)
{
  if(function.hasAvailableExternallyLinkage())
    function.setComdat(nullptr);

  std::string flags;

  if(function.hasFnAttribute(Attribute::AlwaysInline))
    flags += 'a';

  if(function.hasFnAttribute(Attribute::NoDuplicate))
    flags += 'd';

  if(function.hasFnAttribute(Attribute::NoIPA))
    flags += 'i';

  function.addFnAttr(PONY_ATTR_HELD_CHECKED, flags);
  function.removeFnAttr(Attribute::AlwaysInline);
  function.addFnAttr(Attribute::NoInline);
  function.addFnAttr(Attribute::NoDuplicate);
  function.addFnAttr(Attribute::NoIPA);

  for(User* user : function.users())
  {
    auto* call = dyn_cast<CallBase>(user);

    if((call != nullptr) && (called_function(*call) == &function))
      call->removeFnAttr(Attribute::AlwaysInline);
  }
}

static bool release_held_checked(Function& function, bool keep_noipa)
{
  Attribute held = function.getFnAttribute(PONY_ATTR_HELD_CHECKED);

  if(!held.isValid())
    return false;

  StringRef flags = held.getValueAsString();
  function.removeFnAttr(Attribute::NoInline);

  if(flags.contains('a'))
    function.addFnAttr(Attribute::AlwaysInline);

  if(!flags.contains('d'))
    function.removeFnAttr(Attribute::NoDuplicate);

  function.removeFnAttr(PONY_ATTR_HELD_CHECKED);

  if(keep_noipa)
  {
    function.addFnAttr(PONY_ATTR_HELD_NOIPA,
      flags.contains('i') ? "noipa" : "");
  }
  else if(!flags.contains('i'))
  {
    function.removeFnAttr(Attribute::NoIPA);
  }

  return true;
}

static bool release_held_noipa(Function& function)
{
  if(function.hasFnAttribute(PONY_ATTR_HELD_CHECKED))
    return release_held_checked(function, /*keep_noipa=*/false);

  Attribute held = function.getFnAttribute(PONY_ATTR_HELD_NOIPA);

  if(!held.isValid())
    return false;

  if(held.getValueAsString().empty())
    function.removeFnAttr(Attribute::NoIPA);

  function.removeFnAttr(PONY_ATTR_HELD_NOIPA);
  return true;
}

static bool function_has_heap_alloc(const Function& function)
{
  for(const Instruction& inst : instructions(function))
  {
    if(RemoveNativeStoreChecksOfNewObjects::is_heap_allocation(&inst))
      return true;
  }

  return false;
}

// Structural check because MergeFunctionsPass can rename _Unbox thunks.
static bool is_noalloc_wrapper(const Function& function)
{
  if(function.isDeclaration() ||
    !function.hasFnAttribute(PONY_ATTR_GENERATED))
    return false;

  bool has_call = false;

  for(const Instruction& inst : instructions(function))
  {
    const auto* call = dyn_cast<CallBase>(&inst);

    if(call == nullptr)
      continue;

    Function* callee = called_function(*call);

    if((callee != nullptr) && callee->isIntrinsic())
      continue;

    if((callee == nullptr) || !callee->hasFnAttribute(PONY_ATTR_NOALLOC))
      return false;

    has_call = true;
  }

  return has_call;
}

static Function* split_imported_body(Function& function, const Twine& suffix)
{
  std::string name = function.getName().str();
  GlobalValue::VisibilityTypes visibility = function.getVisibility();
  bool dso_local = function.isDSOLocal();
  AttributeList attrs = function.getAttributes();

  function.removeFnAttr(PONY_ATTR_VIRTUAL_TARGET);
  function.setComdat(nullptr);
  function.setName(name + suffix);
  function.setLinkage(GlobalValue::InternalLinkage);

  Function* original = Function::Create(function.getFunctionType(),
    GlobalValue::ExternalLinkage, function.getAddressSpace(), name,
    function.getParent());
  original->setCallingConv(function.getCallingConv());
  original->setAttributes(attrs);
  original->setUnnamedAddr(function.getUnnamedAddr());
  original->setVisibility(visibility);
  original->setDSOLocal(dso_local);

  replace_address(function, *original);
  return original;
}

// Makes an imported function local to this module, which keeps its body.
static void make_local(Function& function,
  SmallVectorImpl<GlobalValue*>& checked_copies)
{
  // The module that defines the function checks it as a virtual target.
  function.removeFnAttr(PONY_ATTR_VIRTUAL_TARGET);

  // The address of an ordinary method doesn't matter. If LTO finds out later
  // that a call through a vtable calls this method, it still finds the body.
  if(function.hasGlobalUnnamedAddr())
  {
    function.setComdat(nullptr);
    function.setLinkage(GlobalValue::InternalLinkage);
    return;
  }

  // C code can compare the address of a bare method. Keep the available
  // externally body on the original symbol so devirtualized calls can inline
  // it, and clone an internal copy for pre-existing direct calls and uninlined
  // checked calls.
  Function* copy = clone_checked_copy(function, ".noalloc_copy",
    /*checked_only=*/false, checked_copies);

  SmallVector<CallBase*, 4> direct_calls;

  for(User* user : function.users())
  {
    auto* call = dyn_cast<CallBase>(user);

    if((call != nullptr) && (called_function(*call) == &function) &&
      (call->getFunction() != copy) && (call->getFunction() != &function))
      direct_calls.push_back(call);
  }

  for(CallBase* call : direct_calls)
    call->setCalledOperand(copy);
}

// The \noalloc\ functions that LTO must not inline where nothing checks the
// result, and the other functions on the way to a call that can run one.
struct CallsToKeep
{
  SmallPtrSet<Function*, 8> functions;
  SmallPtrSet<Function*, 16> on_the_way;
};

// Whether an indirect call can run a \noalloc\ function. Codegen says so for a
// call through a vtable. It marks a call to a bare function with none of these.
static bool can_run_noalloc(const CallBase& call)
{
  return call.isIndirectCall() &&
    (call.hasFnAttr(PONY_ATTR_CAN_RUN_NOALLOC) ||
    !(call.hasFnAttr(PONY_ATTR_VIRTUAL_CALL) || is_checked_call(call)));
}

// Matches direct calls to a set of functions and indirect `can_run_noalloc`
// calls that could reach any address-taken function in that set.
struct CallTargetMatcher
{
  const SmallPtrSetImpl<Function*>& functions;
  const DataLayout& layout;
  SmallSetVector<FunctionType*, 8> addr_taken_types;

  CallTargetMatcher(const SmallPtrSetImpl<Function*>& functions,
    const DataLayout& layout) : functions(functions), layout(layout)
  {
    for(Function* target : functions)
    {
      if(target->hasAddressTaken())
        addr_taken_types.insert(target->getFunctionType());
    }
  }

  bool can_run_any(const CallBase& call) const
  {
    if(Function* callee = called_function(call))
      return functions.contains(callee);

    if(addr_taken_types.empty() || !can_run_noalloc(call))
      return false;

    FunctionType* call_type = call.getFunctionType();
    return any_of(addr_taken_types, [&](FunctionType* target_type) {
      return pony::can_be_target(call_type, target_type, layout); });
  }
};

struct ReverseCallGraph
{
  DenseMap<Function*, SmallSetVector<Function*, 4>> callers;
  MapVector<FunctionType*, SmallSetVector<Function*, 4>> indirect_callers;
  StringMap<SmallSetVector<Function*, 4>> recorded_callers;
  SmallVector<Function*, 16> noalloc_fns;

  template<typename Fn>
  void for_each_caller(Function* function, Fn&& add) const
  {
    auto it = callers.find(function);

    if(it != callers.end())
      for_each(it->second, add);

    if(indirect_callers.empty() ||
      !function->hasFnAttribute(PONY_ATTR_NOALLOC) ||
      !function->hasAddressTaken())
      return;

    FunctionType* fn_type = function->getFunctionType();
    const DataLayout& layout = function->getParent()->getDataLayout();

    for(const auto& [type, functions] : indirect_callers)
    {
      if(pony::can_be_target(type, fn_type, layout))
        for_each(functions, add);
    }
  }
};

static ReverseCallGraph build_reverse_call_graph(Module& module)
{
  ReverseCallGraph graph;

  for(Function& function : module)
  {
    if(function.isDeclaration() ||
      !function.hasFnAttribute(PONY_ATTR_GENERATED))
      continue;

    if(function.hasFnAttribute(PONY_ATTR_NOALLOC))
      graph.noalloc_fns.push_back(&function);

    for(Instruction& inst : instructions(function))
    {
      auto* call = dyn_cast<CallBase>(&inst);

      if(call == nullptr)
        continue;

      Attribute recorded = call->getFnAttr(PONY_ATTR_RECORDED_CALL);

      if(recorded.isValid())
        graph.recorded_callers[recorded.getValueAsString()].insert(&function);

      if(Function* callee = called_function(*call))
        graph.callers[callee].insert(&function);
      else if(can_run_noalloc(*call))
        graph.indirect_callers[call->getFunctionType()].insert(&function);
    }
  }

  return graph;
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
static CallsToKeep find_calls_to_keep(Module& module,
  const ReverseCallGraph& graph)
{
  SmallSetVector<Function*, 16> work;

  for(const auto& entry : graph.recorded_callers)
    work.insert(entry.second.begin(), entry.second.end());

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

    auto it = graph.callers.find(function);

    if(it == graph.callers.end())
      continue;

    for(Function* caller : it->second)
    {
      if(seen.insert(caller).second)
        work.insert(caller);
    }
  }

  Checker checker(module);

  for(Function* function : graph.noalloc_fns)
  {
    AllocInfo found = {};

    if(function->hasAvailableExternallyLinkage() &&
      checker.check(*function, found))
      result.functions.insert(function);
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
    graph.for_each_caller(function, add);
  }

  return result;
}

static bool enqueue_transparent_pointer_operands(const Value* value,
  SmallVectorImpl<const Value*>& work, bool require_pointer_bitcast)
{
  if(const auto* load = dyn_cast<LoadInst>(value))
  {
    work.push_back(load->getPointerOperand());
    return true;
  }

  if(isa<GetElementPtrInst>(value) || isa<AddrSpaceCastInst>(value) ||
    isa<FreezeInst>(value) || (isa<BitCastInst>(value) &&
    (!require_pointer_bitcast || pony::type_contains_pointer(
      cast<User>(value)->getOperand(0)->getType()))))
  {
    work.push_back(cast<User>(value)->getOperand(0));
    return true;
  }

  if(const auto* sel = dyn_cast<SelectInst>(value))
  {
    work.push_back(sel->getTrueValue());
    work.push_back(sel->getFalseValue());
    return true;
  }

  if(const auto* phi = dyn_cast<PHINode>(value))
  {
    for(const Use& incoming : phi->incoming_values())
      work.push_back(incoming.get());
    return true;
  }

  if(const auto* ins = dyn_cast<InsertValueInst>(value))
  {
    work.push_back(ins->getAggregateOperand());
    work.push_back(ins->getInsertedValueOperand());
    return true;
  }

  if(const auto* ext = dyn_cast<ExtractValueInst>(value))
  {
    work.push_back(ext->getAggregateOperand());
    return true;
  }

  if(const auto* ins_elt = dyn_cast<InsertElementInst>(value))
  {
    work.push_back(ins_elt->getOperand(0));
    work.push_back(ins_elt->getOperand(1));
    return true;
  }

  if(const auto* ext_elt = dyn_cast<ExtractElementInst>(value))
  {
    work.push_back(ext_elt->getVectorOperand());
    return true;
  }

  if(const auto* shuf = dyn_cast<ShuffleVectorInst>(value))
  {
    work.push_back(shuf->getOperand(0));
    work.push_back(shuf->getOperand(1));
    return true;
  }

  return false;
}

// Tracks whether a call argument in a checked function may hold a pointer to
// an object allocated in that function or in a checked caller in this module,
// so calls that could let HeapToStack move that object to the stack stay
// inlineable.
class LocalAllocFlow
{
public:
  LocalAllocFlow(Checker& checker,
    const SmallSetVector<Function*, 32>& checked,
    const SmallPtrSetImpl<const Function*>& held_targets) :
    checker(checker), checked(checked), held_targets(held_targets) {}

  void record_indirect_calls(Function& function)
  {
    for(Instruction& inst : instructions(function))
    {
      auto* call = dyn_cast<CallBase>(&inst);

      if((call != nullptr) && (called_function(*call) == nullptr) &&
        can_run_noalloc(*call))
        indirect_calls[call->getFunctionType()].push_back(call);
    }
  }

  void clear_cache()
  {
    known_clean.clear();
    known_dirty.clear();
  }

  bool may_pass_local_object(const CallBase& call)
  {
    return any_of(call.args(), [&](const Use& arg) {
      return may_carry(arg.get());
    });
  }

private:
  Checker& checker;
  const SmallSetVector<Function*, 32>& checked;
  const SmallPtrSetImpl<const Function*>& held_targets;
  MapVector<FunctionType*, SmallVector<const CallBase*, 4>> indirect_calls;
  SmallPtrSet<const Value*, 32> known_clean;
  SmallPtrSet<const Value*, 32> known_dirty;

  static bool alloca_escapes_or_enqueue_stores(const AllocaInst* alloca_inst,
    SmallVectorImpl<const Value*>& out_values)
  {
    SmallVector<const Value*, 8> ptr_work = {alloca_inst};
    SmallPtrSet<const Value*, 8> seen_ptrs = {alloca_inst};

    while(!ptr_work.empty())
    {
      const Value* ptr = ptr_work.pop_back_val();

      for(const User* user : ptr->users())
      {
        if(isa<LoadInst>(user))
          continue;

        if(const auto* ii = dyn_cast<IntrinsicInst>(user))
        {
          if(ii->isLifetimeStartOrEnd())
            continue;
        }

        if(isa<GetElementPtrInst>(user) || isa<BitCastInst>(user) ||
          isa<AddrSpaceCastInst>(user))
        {
          if(seen_ptrs.insert(user).second)
            ptr_work.push_back(user);
          continue;
        }

        if(const auto* store = dyn_cast<StoreInst>(user))
        {
          if((store->getPointerOperand() == ptr) &&
            (store->getValueOperand() != ptr))
          {
            out_values.push_back(store->getValueOperand());
            continue;
          }
        }

        return true;
      }
    }

    return false;
  }

  bool may_carry(const Value* root)
  {
    SmallVector<const Value*, 32> work = {root};
    SmallPtrSet<const Value*, 32> visited;

    while(!work.empty())
    {
      const Value* value = work.pop_back_val();

      if(!type_contains_pointer(value->getType()) || isa<Constant>(value) ||
        known_clean.contains(value))
        continue;

      if(known_dirty.contains(value))
      {
        known_dirty.insert(root);
        return true;
      }

      if(!visited.insert(value).second)
        continue;

      if(const auto* arg = dyn_cast<Argument>(value))
      {
        const Function* parent = arg->getParent();

        if(parent->hasMetadata(PONY_MD_NOALLOC_VERSION) ||
          held_targets.contains(parent))
          continue;

        unsigned idx = arg->getArgNo();

        for(const User* user : parent->users())
        {
          const auto* cb = dyn_cast<CallBase>(user);

          if((cb != nullptr) && (called_function(*cb) == parent) &&
            checked.contains(const_cast<Function*>(cb->getFunction())) &&
            (idx < cb->arg_size()))
            work.push_back(cb->getArgOperand(idx));
        }

        if(!indirect_calls.empty() &&
          parent->hasFnAttribute(PONY_ATTR_NOALLOC) &&
          parent->hasAddressTaken())
        {
          FunctionType* fn_type = parent->getFunctionType();
          const DataLayout& layout = parent->getParent()->getDataLayout();

          for(const auto& [call_type, calls] : indirect_calls)
          {
            if(!pony::can_be_target(call_type, fn_type, layout))
              continue;

            for(const CallBase* cb : calls)
            {
              if(idx < cb->arg_size())
                work.push_back(cb->getArgOperand(idx));
            }
          }
        }

        continue;
      }

      if(const auto* alloca_inst = dyn_cast<AllocaInst>(value))
      {
        if(alloca_escapes_or_enqueue_stores(alloca_inst, work))
        {
          known_dirty.insert(root);
          return true;
        }

        continue;
      }

      if(enqueue_transparent_pointer_operands(value, work,
        /*require_pointer_bitcast=*/true))
        continue;

      // A cross-package primitive constructor is a call before inlining.
      if(const auto* cb = dyn_cast<CallBase>(value))
      {
        Function* callee = called_function(*cb);

        if((callee == nullptr) || callee->isDeclaration() ||
          !callee->hasFnAttribute(PONY_ATTR_GENERATED))
        {
          known_dirty.insert(root);
          return true;
        }

        AllocInfo found = {};

        if(checker.check(*callee, found) ||
          checker.has_recorded_calls(*callee))
        {
          known_dirty.insert(root);
          return true;
        }

        for(const Use& arg : cb->args())
          work.push_back(arg.get());
        continue;
      }

      known_dirty.insert(root);
      return true;
    }

    known_clean.insert(visited.begin(), visited.end());
    return false;
  }
};

struct TargetReach
{
  SmallPtrSet<Function*, 8> noalloc_fns;
  SmallPtrSet<Function*, 32> all_fns;
};

// Finds functions in `module` that reach any function in `targets` through
// one or more PONY_ATTR_RECORDED_CALL hops.
static TargetReach find_target_reaching_noalloc(Module& module,
  const ReverseCallGraph& graph, const SmallVectorImpl<Function*>& targets)
{
  if(graph.recorded_callers.empty())
    return {};

  NamedMDNode* lists = module.getNamedMetadata(PONY_MD_CALL_TARGETS);

  if(lists == nullptr)
    return {};

  StringMap<SmallSetVector<StringRef, 2>> symbol_to_lists;

  for(const MDNode* node : lists->operands())
  {
    StringRef list_name = cast<MDString>(node->getOperand(0))->getString();

    if(!graph.recorded_callers.contains(list_name))
      continue;

    for(unsigned i = 1; i < node->getNumOperands(); i += 2)
    {
      StringRef symbol = cast<MDString>(node->getOperand(i))->getString();
      symbol_to_lists[symbol].insert(list_name);
    }
  }

  SmallVector<Function*, 16> can_reach_work;
  TargetReach result;
  StringSet<> visited_lists;

  auto enqueue_recorded_callers = [&](StringRef sym)
  {
    auto it = symbol_to_lists.find(sym);

    if(it == symbol_to_lists.end())
      return;

    for(StringRef list_name : it->second)
    {
      if(!visited_lists.insert(list_name).second)
        continue;

      auto callers_it = graph.recorded_callers.find(list_name);

      if(callers_it == graph.recorded_callers.end())
        continue;

      for(Function* caller : callers_it->second)
      {
        if(result.all_fns.insert(caller).second)
          can_reach_work.push_back(caller);
      }
    }
  };

  for(Function* target : targets)
    enqueue_recorded_callers(symbol_of(*target));

  if(can_reach_work.empty())
    return {};

  auto add_caller = [&](Function* caller)
  {
    if(result.all_fns.insert(caller).second)
      can_reach_work.push_back(caller);
  };

  while(!can_reach_work.empty())
  {
    Function* function = can_reach_work.pop_back_val();
    graph.for_each_caller(function, add_caller);

    if(function->hasFnAttribute(PONY_ATTR_VIRTUAL_TARGET))
      enqueue_recorded_callers(symbol_of(*function));
  }

  for(Function* function : graph.noalloc_fns)
  {
    if(result.all_fns.contains(function))
      result.noalloc_fns.insert(function);
  }

  if(result.noalloc_fns.empty())
    return {};

  return result;
}

// Detaches user-\noinline\ imported target bodies from their external symbols
// so LTO does not run IPO on them and KeepNoAllocCalls does not localize those
// unversioned bodies instead of calling the defining module's version.
static bool detach_imported_virtual_targets(
  const SmallVectorImpl<Function*>& imported_targets,
  const DenseMap<Function*, Function*>& noinline_imported_copies)
{
  bool changed = false;

  for(Function* F : imported_targets)
  {
    bool has_direct_call = any_of(F->users(), [&](const User* user) {
      const auto* cb = dyn_cast<CallBase>(user);
      return (cb != nullptr) && (called_function(*cb) == F) &&
        (cb->getFunction() != F);
    });

    if(!has_direct_call)
    {
      F->deleteBody();
      F->clearMetadata();
      F->setComdat(nullptr);
    }
    else
    {
      Function* original = split_imported_body(*F, ".noalloc_direct");

      if(Function* copy = noinline_imported_copies.lookup(F))
        copy->setMetadata(PONY_MD_NOALLOC_CHECKED_COPY,
          MDNode::get(original->getContext(), ValueAsMetadata::get(original)));
    }

    changed = true;
  }

  return changed;
}

// Rewrites calls in `checked` functions to helpers in `to_keep.on_the_way`
// onto local copies so LTO can inline their \noalloc\ calls without affecting
// unchecked callers. For helpers in `split_helpers`, keeps separate copies for
// call sites that may pass a locally allocated object and those that do not,
// so a caller that passes a local object does not keep the helper's
// \noalloc\ call inlineable for callers that do not.
static bool clone_helpers_for_checked(const CallsToKeep& to_keep,
  const SmallPtrSetImpl<Function*>& split_helpers,
  SmallSetVector<Function*, 32>& checked, LocalAllocFlow& flow,
  const DenseMap<Function*, Function*>& preseeded_clean_copies)
{
  DenseMap<Function*, Function*> clean_copies = preseeded_clean_copies;
  bool changed = false;

  if(split_helpers.empty())
  {
    for(size_t i = 0; i < checked.size(); i++)
    {
      for(Instruction& inst : instructions(*checked[i]))
      {
        auto* call = dyn_cast<CallBase>(&inst);
        Function* callee = (call != nullptr) ? called_function(*call) : nullptr;

        if((callee == nullptr) || !to_keep.on_the_way.contains(callee))
          continue;

        Function*& copy = clean_copies[callee];

        if(copy == nullptr)
        {
          copy = clone_local(callee, ".noalloc_copy");
          copy->addFnAttr(PONY_ATTR_CHECKED_ONLY);
          checked.insert(copy);
        }

        call->setCalledOperand(copy);
        changed = true;
      }
    }

    return changed;
  }

  struct PendingCall
  {
    CallBase* call;
    Function* orig;
  };

  DenseMap<Function*, Function*> alloc_copies;
  SmallVector<PendingCall, 32> pending;

  auto collect_calls = [&](Function* function)
  {
    flow.record_indirect_calls(*function);

    for(Instruction& inst : instructions(*function))
    {
      auto* call = dyn_cast<CallBase>(&inst);
      Function* callee = (call != nullptr) ? called_function(*call) : nullptr;

      if((callee != nullptr) && to_keep.on_the_way.contains(callee))
        pending.push_back({call, callee});
    }
  };

  for(Function* function : checked)
    collect_calls(function);

  for(;;)
  {
    SmallVector<std::pair<PendingCall, bool>, 16> rewrites;
    SmallVector<PendingCall, 32> next_pending;

    for(PendingCall p : pending)
    {
      bool can_split = split_helpers.contains(p.orig);
      bool dirty = can_split && flow.may_pass_local_object(*p.call);
      Function* copy = dirty ? alloc_copies.lookup(p.orig) :
        clean_copies.lookup(p.orig);

      if(called_function(*p.call) != copy)
        rewrites.push_back({p, dirty});

      if(can_split && !dirty)
        next_pending.push_back(p);
    }

    pending = std::move(next_pending);

    if(rewrites.empty())
      break;

    for(const auto& [p, dirty] : rewrites)
    {
      auto& map = dirty ? alloc_copies : clean_copies;
      const char* suffix = dirty ? ".noalloc_alloc_copy" : ".noalloc_copy";
      Function*& copy = map[p.orig];

      if(copy == nullptr)
      {
        copy = clone_local(p.orig, suffix);
        copy->addFnAttr(PONY_ATTR_CHECKED_ONLY);

        if(checked.insert(copy))
          collect_calls(copy);
      }

      p.call->setCalledOperand(copy);
      changed = true;
    }

    flow.clear_cache();
  }

  return changed;
}

// Whether an imported \noalloc\ function's internal checked copy can stand in
// for it during HeapToStack capture inspection while direct calls stay on the
// imported symbol. Imported Pony-generated \noalloc\ functions have
// ExternalLinkage in their defining module and are never replaced by
// .noalloc_version or .noalloc_unchecked. Keeping their copies in
// llvm.compiler.used blocks in-place IPSCCP argument folding, DAE, and
// ArgPromotion on the copy, and checked-copy lookups ignore IPSCCP clones
// outside llvm.compiler.used. Pony-generated \noalloc\ IR does not depend on
// cross-module undef/poison refinement for pointer capture. Earlier-pass
// helper/version rewrites in KeepNoAllocCalls and PONY_ATTR_HELD_CHECKED
// inlining in InlineHeldCheckedTargets preserve capture soundness for Pony IR
// because both versions come from the same Pony source. If any heap allocation
// remains in the compiled \noalloc\ symbol, NoAllocCheck in the defining
// module rejects it.
static bool is_inspectable_imported_noalloc_target(const Function& fn)
{
  return fn.isDeclarationForLinker() &&
    !fn.isInterposable() &&
    fn.hasFnAttribute(PONY_ATTR_GENERATED) &&
    fn.hasFnAttribute(PONY_ATTR_NOALLOC) &&
    !fn.hasFnAttribute(PONY_ATTR_NEEDS_FFI) &&
    !fn.hasFnAttribute(Attribute::NoIPA);
}

static bool create_imported_noalloc_checked_copies(Module& module,
  const SmallPtrSetImpl<Function*>& seen,
  SmallVectorImpl<GlobalValue*>& checked_copies,
  DenseMap<Function*, Function*>& noalloc_checked_copies,
  SmallSetVector<Function*, 32>& checked)
{
  SmallVector<Function*, 8> candidates;

  for(Function& F : module)
  {
    if(F.hasAvailableExternallyLinkage() && seen.contains(&F) &&
      is_inspectable_imported_noalloc_target(F) &&
      any_of(F.args(), [](const Argument& a) {
        return type_contains_pointer(a.getType());
      }))
      candidates.push_back(&F);
  }

  if(candidates.empty())
    return false;

  bool any_alloc = any_of(seen, [](Function* F) {
    return function_has_heap_alloc(*F);
  });

  if(!any_alloc)
    return false;

  for(Function* F : candidates)
  {
    Function* copy = clone_checked_copy(*F, ".noalloc_checked_copy",
      /*checked_only=*/true, checked_copies);
    noalloc_checked_copies[F] = copy;
    checked.insert(copy);
  }

  return true;
}

static bool has_target_reach_noinline(const CallBase& call)
{
  return call.getAttributes().hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE);
}

static void set_target_reach_noinline(CallBase& call)
{
  call.removeFnAttr(Attribute::AlwaysInline);
  call.setIsNoInline();
  call.addFnAttr(Attribute::get(call.getContext(),
    PONY_ATTR_TARGET_REACH_NOINLINE));
}

static void clear_target_reach_noinline(CallBase& call)
{
  call.removeFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE);
  call.removeFnAttr(Attribute::NoInline);
}

static bool has_callsite_noinline(const CallBase& call)
{
  return call.getAttributes().hasFnAttr(Attribute::NoInline);
}

static bool is_user_noinline(const Function& F)
{
  return F.hasFnAttribute(Attribute::NoInline) &&
    !F.hasFnAttribute(PONY_ATTR_HELD_INLINE) &&
    !F.hasFnAttribute(PONY_ATTR_HELD_CHECKED);
}

static bool is_allowed_inline_asm(const CallBase& cb)
{
  return cb.hasFnAttr(PONY_ATTR_NOALLOC) || pony::isGcRootBorrow(cb);
}

static bool is_disallowed_non_generated_call(const CallBase& cb,
  const Function& callee)
{
  if(callee.hasFnAttribute(PONY_ATTR_NEEDS_FFI) ||
    cb.hasFnAttr(PONY_ATTR_NOALLOC))
    return false;

  return disallowed_callee_description(callee) != nullptr;
}

// Reports whether redirecting a direct call onto root (or a copy reachable
// from it) exposes a call that NoAllocCheck records or rejects. When
// pre_inlining is true, also returns true for indirect calls that can run a
// \noalloc\ function and follows non-user-noinline \noalloc\ callees that LTO
// can still inline before ResolveCheckedCalls runs.
static bool copy_exposes_caller_check(const Function& root,
  const DenseMap<Function*, Function*>& checked_copies,
  DenseMap<const Function*, bool>& memo, bool pre_inlining)
{
  auto root_it = memo.find(&root);

  if(root_it != memo.end())
    return root_it->second;

  SmallVector<const Function*, 16> work = {&root};
  SmallPtrSet<const Function*, 16> seen = {&root};

  auto maybe_enqueue_pre_inlining_noalloc = [&](const CallBase& call,
    Function* callee)
  {
    if(pre_inlining && !callee->isDeclaration() &&
      !callee->isIntrinsic() &&
      callee->hasFnAttribute(PONY_ATTR_GENERATED) &&
      !callee->hasFnAttribute(PONY_ATTR_NEEDS_FFI) &&
      callee->hasFnAttribute(PONY_ATTR_NOALLOC) &&
      (!has_callsite_noinline(call) || has_target_reach_noinline(call)) &&
      !is_user_noinline(*callee) &&
      seen.insert(callee).second)
      work.push_back(callee);
  };

  while(!work.empty())
  {
    const Function* fn = work.pop_back_val();
    auto it = memo.find(fn);

    if(it != memo.end())
    {
      if(it->second)
      {
        memo[&root] = true;
        return true;
      }

      continue;
    }

    for(const Instruction& inst : instructions(*fn))
    {
      const auto* cb = dyn_cast<CallBase>(&inst);

      if((cb == nullptr) || cb->hasFnAttr(PONY_ATTR_NEEDS_FFI))
        continue;

      if(cb->hasFnAttr(PONY_ATTR_RECORDED_CALL))
      {
        Function* callee = called_function(*cb);

        if(callee == nullptr)
        {
          memo[&root] = true;
          return true;
        }

        if(!needs_record(callee))
        {
          maybe_enqueue_pre_inlining_noalloc(*cb, callee);
          continue;
        }

        if(!has_target_reach_noinline(*cb))
        {
          if(Function* copy = checked_copies.lookup(callee))
          {
            if(seen.insert(copy).second)
              work.push_back(copy);

            continue;
          }
        }

        if(!can_skip_call(callee))
        {
          if(seen.insert(callee).second)
            work.push_back(callee);

          continue;
        }

        memo[&root] = true;
        return true;
      }

      Function* callee = called_function(*cb);

      if(callee == nullptr)
      {
        if(cb->isInlineAsm())
        {
          if(!is_allowed_inline_asm(*cb))
          {
            memo[&root] = true;
            return true;
          }

          continue;
        }

        if(!cb->hasFnAttr(PONY_ATTR_NOALLOC) ||
          (pre_inlining &&
            (!has_callsite_noinline(*cb) || has_target_reach_noinline(*cb)) &&
            can_run_noalloc(*cb)))
        {
          memo[&root] = true;
          return true;
        }

        continue;
      }

      if(callee->isIntrinsic() || callee->hasFnAttribute(PONY_ATTR_NEEDS_FFI))
        continue;

      if(!callee->hasFnAttribute(PONY_ATTR_GENERATED))
      {
        if(is_disallowed_non_generated_call(*cb, *callee))
        {
          memo[&root] = true;
          return true;
        }

        continue;
      }

      if(callee->hasFnAttribute(PONY_ATTR_NOALLOC))
      {
        maybe_enqueue_pre_inlining_noalloc(*cb, callee);
        continue;
      }

      if(!has_target_reach_noinline(*cb))
      {
        if(Function* copy = checked_copies.lookup(callee))
        {
          if(seen.insert(copy).second)
            work.push_back(copy);

          continue;
        }
      }

      if(callee->isDeclaration())
      {
        if(!cb->hasFnAttr(PONY_ATTR_NOALLOC))
        {
          memo[&root] = true;
          return true;
        }

        continue;
      }

      if(seen.insert(callee).second)
        work.push_back(callee);
    }
  }

  for(const Function* fn : seen)
    memo[fn] = false;

  return false;
}

static bool wire_direct_noinline_noalloc_copies(
  const SmallVectorImpl<GlobalValue*>& checked_copies,
  const SmallSetVector<Function*, 32>& checked,
  const DenseMap<Function*, Function*>& noalloc_checked_copies,
  const DenseMap<Function*, Function*>& clean_copies)
{
  if(noalloc_checked_copies.empty())
    return false;

  SmallSetVector<Function*, 32> callers_to_wire;

  for(GlobalValue* gv : checked_copies)
    callers_to_wire.insert(cast<Function>(gv));

  for(Function* F : checked)
  {
    if(function_has_heap_alloc(*F))
      callers_to_wire.insert(F);
  }

  DenseMap<const Function*, bool> rec_memo;
  bool changed = false;

  for(Function* F : callers_to_wire)
  {
    for(Instruction& inst : instructions(*F))
    {
      auto* call = dyn_cast<CallBase>(&inst);

      if((call == nullptr) || has_target_reach_noinline(*call))
        continue;

      Function* callee = called_function(*call);

      if(callee == nullptr)
        continue;

      Function* copy = noalloc_checked_copies.lookup(callee);

      if((copy != nullptr) && callee->hasFnAttribute(Attribute::NoInline) &&
        (copy != F) &&
        !copy_exposes_caller_check(*copy, clean_copies, rec_memo,
          /*pre_inlining=*/true))
      {
        call->setCalledOperand(copy);
        changed = true;
      }
    }
  }

  return changed;
}

static bool keep_calls(Module& module, const CallsToKeep& to_keep,
  const ReverseCallGraph& graph, const SmallPtrSetImpl<Function*>& seen,
  SmallVectorImpl<GlobalValue*>& checked_copies)
{
  Checker checker(module);
  SmallSetVector<Function*, 32> checked;
  SmallVector<Function*, 4> held_local_targets;
  SmallVector<Function*, 4> noinline_local_targets;
  SmallVector<Function*, 4> held_imported_targets;
  SmallVector<Function*, 4> noinline_imported_targets;
  SmallVector<Function*, 4> protected_targets;

  for(Function& function : module)
  {
    // Include available_externally \noalloc\ definitions so their helper calls
    // are rewritten onto checked helper copies too.
    if(!function.isDeclaration() &&
      !function.hasFnAttribute(PONY_ATTR_NEEDS_FFI) &&
      function.hasFnAttribute(PONY_ATTR_NOALLOC))
    {
      checked.insert(&function);
    }
    else if(to_keep.on_the_way.contains(&function) && has_own_check(function))
    {
      AllocInfo found = {};
      bool may_need_version = checker.check(function, found) ||
        checker.has_recorded_calls(function);

      if(is_only_virtual_target(&function))
      {
        if(function.hasFnAttribute(Attribute::NoInline))
          noinline_local_targets.push_back(&function);
        else
          held_local_targets.push_back(&function);

        if(may_need_version)
          protected_targets.push_back(&function);
      }
      else if(function.hasAvailableExternallyLinkage())
      {
        if(function.hasFnAttribute(Attribute::NoInline))
          noinline_imported_targets.push_back(&function);
        else
          held_imported_targets.push_back(&function);

        if(may_need_version)
          protected_targets.push_back(&function);
      }
    }
  }

  TargetReach target_reach;

  if(!protected_targets.empty())
    target_reach = find_target_reaching_noalloc(module, graph,
      protected_targets);

  SmallVector<GlobalValue*, 4> versions;
  SmallPtrSet<const Function*, 8> held_targets;
  DenseMap<Function*, Function*> noinline_imported_copies;
  DenseMap<Function*, Function*> preseeded_clean_copies;
  DenseMap<Function*, Function*> noalloc_checked_copies;
  bool changed = false;

  // Register held targets and clone all checked copies and unchecked snapshots
  // from untouched originals before rewriting any calls.
  for(Function* target : held_local_targets)
  {
    checked.insert(target);
    held_targets.insert(target);
  }

  for(Function* target : held_imported_targets)
  {
    checked.insert(target);
    held_targets.insert(target);
  }

  for(Function* target : noinline_local_targets)
  {
    Function* version = clone_local(target, ".noalloc_version");
    remap_self_calls(*version, *target);
    version->setMetadata(PONY_MD_NOALLOC_VERSION,
      MDNode::get(module.getContext(), ValueAsMetadata::get(target)));
    versions.push_back(version);
    preseeded_clean_copies[target] = version;
    checked.insert(version);
  }

  for(Function* F : noinline_imported_targets)
  {
    Function* copy = clone_checked_copy(*F, ".noalloc_checked_copy",
      /*checked_only=*/true, checked_copies);
    noinline_imported_copies[F] = copy;
    preseeded_clean_copies[F] = copy;
    checked.insert(copy);
    changed = true;
  }

  // Fallback checked copies for imported held targets in case a call survives
  // InlineHeldCheckedTargets uninlined past EliminateAvailableExternallyPass.
  for(Function* F : held_imported_targets)
  {
    Function* copy = clone_checked_copy(*F, ".noalloc_checked_copy",
      /*checked_only=*/true, checked_copies);
    checked.insert(copy);
    held_targets.insert(copy);
    changed = true;
  }

  changed |= create_imported_noalloc_checked_copies(module, seen,
    checked_copies, noalloc_checked_copies, checked);

  DenseMap<Function*, Function*> unchecked_map;
  DenseMap<Function*, Function*> direct_map;

  for(Function* target : held_local_targets)
  {
    Function* unchecked = clone_local(target, ".noalloc_unchecked");
    unchecked->setMetadata(PONY_MD_NOALLOC_UNCHECKED,
      MDNode::get(module.getContext(), ValueAsMetadata::get(target)));
    versions.push_back(unchecked);
    unchecked_map[target] = unchecked;
  }

  for(bool added = true; added;)
  {
    added = false;

    for(Function* F : held_imported_targets)
    {
      if(direct_map.contains(F))
        continue;

      bool has_unchecked_direct = any_of(F->users(), [&](const User* user) {
        const auto* cb = dyn_cast<CallBase>(user);
        return (cb != nullptr) && (called_function(*cb) == F) &&
          !checked.contains(const_cast<Function*>(cb->getFunction()));
      });

      if(has_unchecked_direct)
      {
        direct_map[F] = clone_local(F, ".noalloc_direct");
        added = true;
        changed = true;
      }
    }
  }

  // Clone helpers for checked functions before redirecting non-checked direct
  // calls so checked helper copies are cloned from untouched helpers rather
  // than inheriting calls to unchecked snapshots.
  LocalAllocFlow flow(checker, checked, held_targets);
  changed |= clone_helpers_for_checked(to_keep, target_reach.all_fns, checked,
    flow, preseeded_clean_copies);

  auto redirect_non_checked = [&](const DenseMap<Function*, Function*>& map)
  {
    for(const auto& [orig, copy] : map)
    {
      SmallVector<CallBase*, 4> to_redirect;

      for(User* user : orig->users())
      {
        auto* call = dyn_cast<CallBase>(user);

        if((call != nullptr) && (called_function(*call) == orig) &&
          !checked.contains(call->getFunction()))
          to_redirect.push_back(call);
      }

      for(CallBase* call : to_redirect)
      {
        call->setCalledOperand(copy);
        changed = true;
      }
    }
  };

  redirect_non_checked(unchecked_map);
  redirect_non_checked(direct_map);

  // Versions and virtual-only unchecked snapshots have no direct callers until
  // NoAllocCheck selects them, so keep them alive past GlobalDCE.
  if(!versions.empty())
  {
    appendToCompilerUsed(module, versions);
    changed = true;
  }

  // Hold non-user-noinline targets after helper cloning so helper copies for
  // direct checked callers do not inherit noinline, noduplicate, or noipa.
  for(Function* target : held_local_targets)
  {
    hold_checked_target(*target);
    changed = true;
  }

  for(Function* target : held_imported_targets)
  {
    hold_checked_target(*target);
    changed = true;
  }

  auto mark_noinline = [&](CallBase& call)
  {
    call.removeFnAttr(Attribute::AlwaysInline);
    call.setIsNoInline();
    changed = true;
  };

  CallTargetMatcher keep_matcher(to_keep.functions, module.getDataLayout());

  for(Function& function : module)
  {
    if(checked.contains(&function))
      continue;

    for(Instruction& inst : instructions(function))
    {
      auto* call = dyn_cast<CallBase>(&inst);

      if((call != nullptr) && !call->isNoInline() &&
        keep_matcher.can_run_any(*call))
        mark_noinline(*call);
    }
  }

  SmallPtrSet<Function*, 8> inlineable_target_reach;

  for(Function* fn : target_reach.noalloc_fns)
  {
    if(!fn->hasFnAttribute(Attribute::NoInline))
      inlineable_target_reach.insert(fn);
  }

  if(!inlineable_target_reach.empty())
  {
    CallTargetMatcher target_matcher(inlineable_target_reach,
      module.getDataLayout());

    for(Function* function : checked)
    {
      for(Instruction& inst : instructions(*function))
      {
        auto* call = dyn_cast<CallBase>(&inst);

        if((call == nullptr) || call->isNoInline())
          continue;

        if(target_matcher.can_run_any(*call) &&
          !flow.may_pass_local_object(*call))
        {
          set_target_reach_noinline(*call);
          changed = true;
        }
      }
    }
  }

  changed |= wire_direct_noinline_noalloc_copies(checked_copies, checked,
    noalloc_checked_copies, preseeded_clean_copies);

  changed |= detach_imported_virtual_targets(noinline_imported_targets,
    noinline_imported_copies);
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
// pipeline doesn't. The full-LTO pipeline runs HeapToStack only after LLVM's
// inliner has finished, so there the copy still has the allocation, and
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
  bool has_noalloc_def = false;

  for(auto &F : M)
  {
    if(!F.isDeclaration() && F.hasFnAttribute(PONY_ATTR_GENERATED) &&
      F.hasFnAttribute(PONY_ATTR_NOALLOC))
      has_noalloc_def = true;

    // An imported function is checked in its own module.
    if(!F.isDeclarationForLinker() && has_own_check(F) &&
      seen.insert(&F).second)
      work.push_back(&F);
  }

  bool changed = false;
  virtual_targets_t targets;

  if(M.getNamedMetadata(PONY_MD_CALL_TARGETS) == nullptr)
    targets = find_virtual_targets(M);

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
        // allocate, so only functions with their own check and generated
        // wrappers whose direct calls all target PONY_ATTR_NOALLOC functions
        // matter.
        bool noalloc = is_checked_call(*CB);

        if(!CB->isInlineAsm() && (noalloc ? noalloc_types : types).insert(
          CB->getFunctionType()).second)
        {
          for(auto &target : M)
          {
            if(!target.isDeclaration() && target.hasAddressTaken() &&
              target.hasFnAttribute(PONY_ATTR_GENERATED) &&
              !seen.contains(&target) &&
              can_be_target(CB->getFunctionType(), target.getFunctionType(),
                M.getDataLayout()) &&
              (!noalloc || has_own_check(target) ||
                is_noalloc_wrapper(target)) &&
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
      } else if(!is_codegen_non_alloc_function(*callee)) {
        CB->setIsNoInline();
        changed = true;
      }
    }
  }

  SmallVector<GlobalValue*, 8> checked_copies;

  if(has_noalloc_def)
  {
    ReverseCallGraph graph = build_reverse_call_graph(M);
    CallsToKeep to_keep = find_calls_to_keep(M, graph);

    if(!to_keep.functions.empty())
    {
      changed |= keep_calls(M, to_keep, graph, seen, checked_copies);
    }
    else
    {
      SmallSetVector<Function*, 32> checked;
      DenseMap<Function*, Function*> noalloc_checked_copies;

      for(Function& F : M)
      {
        if(is_local_noalloc(F))
          checked.insert(&F);
      }

      changed |= create_imported_noalloc_checked_copies(M, seen, checked_copies,
        noalloc_checked_copies, checked);
      DenseMap<Function*, Function*> clean_copies;
      changed |= wire_direct_noinline_noalloc_copies(checked_copies, checked,
        noalloc_checked_copies, clean_copies);
    }
  }

  // ThinLTO drops the body of an imported function before NoAllocCheck runs.
  // Run after find_calls_to_keep and keep_calls, which inspect
  // available_externally linkage and hold or detach imported virtual targets
  // first.
  SmallVector<Function*, 16> to_localize;

  for(Function& F : M)
  {
    if(F.hasAvailableExternallyLinkage() && seen.contains(&F) &&
      F.hasFnAttribute(PONY_ATTR_GENERATED) &&
      !F.hasFnAttribute(PONY_ATTR_NOALLOC) &&
      !F.hasFnAttribute(PONY_ATTR_NEEDS_FFI) &&
      !F.hasFnAttribute(PONY_ATTR_HELD_CHECKED))
      to_localize.push_back(&F);
  }

  for(Function* F : to_localize)
  {
    make_local(*F, checked_copies);
    changed = true;
  }

  if(!checked_copies.empty())
  {
    appendToCompilerUsed(M, checked_copies);
    changed = true;
  }

  if(hold)
    changed |= hold_functions(M);

  return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();
}

static bool is_checked_only_function(const Function& F)
{
  return is_local_noalloc(F) || F.hasMetadata(PONY_MD_NOALLOC_VERSION) ||
    F.hasFnAttribute(PONY_ATTR_CHECKED_ONLY) ||
    F.hasFnAttribute(PONY_ATTR_HELD_CHECKED);
}

static bool all_defined_refs_are_descendants(const Function& callee,
  LazyCallGraph& CG, LazyCallGraph::RefSCC& RC)
{
  SmallPtrSet<const Function*, 8> refs;
  SmallVector<Constant*, 8> const_work;
  SmallPtrSet<Constant*, 8> visited_consts;

  for(const Instruction& inst : instructions(callee))
  {
    if(const auto* call = dyn_cast<CallBase>(&inst))
    {
      if(Function* direct = called_function(*call))
      {
        if(!direct->isDeclaration())
          refs.insert(direct);
      }
    }

    for(const Use& op : inst.operands())
    {
      if(auto* c = dyn_cast<Constant>(op.get()))
      {
        if(visited_consts.insert(c).second)
          const_work.push_back(c);
      }
    }
  }

  LazyCallGraph::visitReferences(const_work, visited_consts,
    [&](Function& ref) {
      if(!ref.isDeclaration())
        refs.insert(&ref);
    });

  for(const Function* ref : refs)
  {
    LazyCallGraph::Node* node = CG.lookup(*ref);
    LazyCallGraph::RefSCC* target_rc =
      (node != nullptr) ? CG.lookupRefSCC(*node) : nullptr;

    if((target_rc == nullptr) ||
      ((target_rc != &RC) && !RC.isAncestorOf(*target_rc)))
      return false;
  }

  return true;
}

enum class ArgPointerOrigin
{
  None,
  FromArg,
  FromLocalHeapAlloc
};

struct ArgOriginInfo
{
  ArgPointerOrigin origin;
  bool invariant;
};

static ArgOriginInfo classify_arg_pointer_origin(const Value* root)
{
  SmallVector<const Value*, 32> work = {root};
  SmallPtrSet<const Value*, 32> visited;
  unsigned steps = 0;
  constexpr unsigned MAX_STEPS = 256;
  bool saw_arg = false;
  bool invariant = true;

  while(!work.empty() && (steps < MAX_STEPS))
  {
    const Value* value = work.pop_back_val();

    if(!type_contains_pointer(value->getType()) || isa<Constant>(value) ||
      !visited.insert(value).second)
      continue;

    steps++;

    if(RemoveNativeStoreChecksOfNewObjects::is_heap_allocation(value))
      return {ArgPointerOrigin::FromLocalHeapAlloc, false};

    if(isa<Argument>(value))
    {
      saw_arg = true;
      continue;
    }

    if(const auto* alloca_inst = dyn_cast<AllocaInst>(value))
    {
      invariant = false;
      SmallVector<const Value*, 8> ptr_work = {alloca_inst};
      SmallPtrSet<const Value*, 8> seen_ptrs = {alloca_inst};

      while(!ptr_work.empty() && (steps < MAX_STEPS))
      {
        const Value* ptr = ptr_work.pop_back_val();
        steps++;

        for(const User* user : ptr->users())
        {
          if(isa<GetElementPtrInst>(user) || isa<BitCastInst>(user) ||
            isa<AddrSpaceCastInst>(user))
          {
            if(seen_ptrs.insert(user).second)
              ptr_work.push_back(user);
          }
          else if(const auto* store = dyn_cast<StoreInst>(user))
          {
            if((store->getPointerOperand() == ptr) &&
              (store->getValueOperand() != ptr))
              work.push_back(store->getValueOperand());
          }
          else if(const auto* mt = dyn_cast<MemTransferInst>(user))
          {
            if((mt->getRawDest() == ptr) && (mt->getRawSource() != ptr))
              work.push_back(mt->getRawSource());
          }
        }
      }

      continue;
    }

    if(const auto* gep = dyn_cast<GetElementPtrInst>(value))
    {
      if(!gep->hasAllConstantIndices())
        invariant = false;
    }
    else if(const auto* sel = dyn_cast<SelectInst>(value))
    {
      if(!isa<Constant>(sel->getCondition()) &&
        !isa<Argument>(sel->getCondition()))
        invariant = false;
    }
    else if(const auto* ins_elt = dyn_cast<InsertElementInst>(value))
    {
      if(!isa<Constant>(ins_elt->getOperand(2)))
        invariant = false;
    }
    else if(const auto* ext_elt = dyn_cast<ExtractElementInst>(value))
    {
      if(!isa<Constant>(ext_elt->getIndexOperand()))
        invariant = false;
    }
    else if(isa<PHINode>(value))
    {
      invariant = false;
    }

    if(enqueue_transparent_pointer_operands(value, work,
      /*require_pointer_bitcast=*/false))
      continue;

    invariant = false;

    if(const auto* cb = dyn_cast<CallBase>(value))
    {
      if(const Value* ret_arg = cb->getReturnedArgOperand())
        work.push_back(ret_arg);

      if(cb->getAttributes().hasFnAttr(PONY_ATTR_NEWCALL) &&
        (cb->arg_size() > 0))
        work.push_back(cb->getArgOperand(0));
    }
  }

  if(!work.empty())
    invariant = false;

  return {saw_arg ? ArgPointerOrigin::FromArg : ArgPointerOrigin::None,
    invariant};
}

static ArgOriginInfo classify_call_arg_origin(const CallBase& call)
{
  ArgPointerOrigin origin = ArgPointerOrigin::None;
  bool invariant = true;

  for(const Use& arg : call.args())
  {
    if(!type_contains_pointer(arg->getType()))
      continue;

    ArgOriginInfo info = classify_arg_pointer_origin(arg.get());
    invariant &= info.invariant;

    if(info.origin == ArgPointerOrigin::FromLocalHeapAlloc)
      return {ArgPointerOrigin::FromLocalHeapAlloc, false};

    if(info.origin == ArgPointerOrigin::FromArg)
      origin = ArgPointerOrigin::FromArg;
  }

  return {origin, invariant};
}

static Function* linked_target_from_md_node(const MDNode* node)
{
  if(node == nullptr)
    return nullptr;

  auto* val = dyn_cast_or_null<ValueAsMetadata>(node->getOperand(0));
  return (val != nullptr) ? dyn_cast<Function>(val->getValue()) : nullptr;
}

// Checking llvm.compiler.used membership excludes IPSCCP-specialized clones
// that inherit metadata without being registered.
template<typename Fn>
static bool for_each_compiler_used_function(const Module& M, Fn&& fn)
{
  const GlobalVariable* gv = M.getNamedGlobal("llvm.compiler.used");

  if((gv == nullptr) || !gv->hasInitializer())
    return false;

  for(const Use& op : gv->getInitializer()->operands())
  {
    if(const auto* F = dyn_cast<Function>(op.get()->stripPointerCasts()))
      fn(*F);
  }

  return true;
}

static Function* checked_copy_target(const Function& F, unsigned md_kind)
{
  if(F.isDeclaration())
    return nullptr;

  Function* orig = linked_target_from_md_node(F.getMetadata(md_kind));

  if((orig == nullptr) || (orig == &F) ||
    orig->hasFnAttribute(PONY_ATTR_NEEDS_FFI) ||
    (orig->getFunctionType() != F.getFunctionType()))
    return nullptr;

  return orig;
}

static bool is_stale_target_reach_callee(const CallBase& call,
  const Function& callee)
{
  if(is_user_noinline(callee) ||
    callee.hasFnAttribute(PONY_ATTR_HELD_CHECKED))
    return true;

  if(callee.hasFnAttribute(PONY_ATTR_NOALLOC))
    return false;

  // Keep direct \noalloc\ calls (which lack PONY_ATTR_CAN_RUN_NOALLOC);
  // devirtualized virtual calls fall through to the wrapper check below.
  if(call.getAttributes().hasFnAttr(PONY_ATTR_NOALLOC) &&
    !call.getAttributes().hasFnAttr(PONY_ATTR_CAN_RUN_NOALLOC))
    return false;

  return callee.hasFnAttribute(PONY_ATTR_VIRTUAL_TARGET) ||
    !is_noalloc_wrapper(callee);
}

static bool is_stale_target_reach_noinline(const CallBase& call)
{
  if(!has_target_reach_noinline(call))
    return false;

  const Function* callee = called_function(call);
  return (callee != nullptr) && is_stale_target_reach_callee(call, *callee);
}

static bool strip_stale_target_reach_noinline(CallBase& call)
{
  if(!is_stale_target_reach_noinline(call))
    return false;

  clear_target_reach_noinline(call);
  return true;
}

static bool is_inlineable_target_reach_callee(const CallBase& call,
  const Function* callee, const Function* caller_fn)
{
  return (callee != nullptr) && (callee != caller_fn) &&
    !callee->isDeclaration() &&
    callee->hasFnAttribute(PONY_ATTR_GENERATED) &&
    !callee->hasFnAttribute(PONY_ATTR_NEEDS_FFI) &&
    !is_user_noinline(*callee) &&
    (call.getFunctionType() == callee->getFunctionType());
}

class InlineHeldCheckedTargets::CheckedCopyLookup
{
public:
  void bind(Module& M)
  {
    GlobalVariable* gv = M.getNamedGlobal("llvm.compiler.used");
    size_t gv_ops = ((gv != nullptr) && gv->hasInitializer()) ?
      gv->getInitializer()->getNumOperands() : 0;

    // Require gv != nullptr so a nulled WeakVH cannot match a new Module at
    // the same address that also lacks llvm.compiler.used.
    if((module == &M) && (gv != nullptr) && (compiler_used_gv == gv) &&
      (compiler_used_ops == gv_ops))
      return;

    module = &M;
    compiler_used_gv = gv;
    compiler_used_ops = gv_ops;
    initialized = false;
    checked_copies.clear();
    exposed_memo.clear();
  }

  void clear_exposed_cache()
  {
    exposed_memo.clear();
  }

  // Returns the body to inspect for `target`, or nullptr if none is available.
  // For a held target, returns `target` (which carries NoIPA, so HeapToStack
  // treats it as capturing).
  const Function* resolve_target_body(const Function* target)
  {
    if(target == nullptr)
      return nullptr;

    if(!target->isDeclaration() &&
      target->hasFnAttribute(PONY_ATTR_HELD_CHECKED))
      return target;

    if(!target->isDeclarationForLinker() &&
      !target->hasFnAttribute(PONY_ATTR_VIRTUAL_TARGET))
      return target;

    bool imported_noalloc = target->isDeclarationForLinker() &&
      target->hasFnAttribute(PONY_ATTR_NOALLOC);

    if(!imported_noalloc || is_inspectable_imported_noalloc_target(*target))
    {
      init();

      if(const Function* copy =
        checked_copies.lookup(const_cast<Function*>(target)))
      {
        if((checked_copy_target(*copy, checked_copy_md) == target) ||
          (!imported_noalloc &&
            (checked_copy_target(*copy, version_md) == target)))
          return copy;
      }
    }

    return (target->isDeclaration() ||
      (target->isDeclarationForLinker() && is_user_noinline(*target))) ?
      nullptr : target;
  }

  // Whether `body` is a checked copy of an imported \noalloc\ target that
  // exposes calls NoAllocCheck records or rejects (so ResolveCheckedCalls will
  // not redirect calls onto `body`).
  bool is_exposed_noalloc_copy(const Function* target, const Function* body)
  {
    if((target == nullptr) || (body == nullptr) || (body == target) ||
      !is_inspectable_imported_noalloc_target(*target))
      return false;

    init();
    return copy_exposes_caller_check(*body, checked_copies, exposed_memo,
      /*pre_inlining=*/true);
  }

  bool is_exposed_noalloc_copy_fn(const Function& F)
  {
    init();
    Function* orig = checked_copy_target(F, checked_copy_md);
    return is_exposed_noalloc_copy(orig, &F);
  }

  // Body resolver used inside an unredirected imported \noalloc\ copy.
  // ResolveCheckedCalls leaves calls inside that copy unrewritten, so this
  // resolves only inspectable imported \noalloc\ copies and exact local
  // definitions (skipping .noalloc_version and non-\noalloc\ checked copies).
  const Function* resolve_inspectable_noalloc_body(const Function* target)
  {
    if(target == nullptr)
      return nullptr;

    if(is_inspectable_imported_noalloc_target(*target))
    {
      init();

      if(const Function* copy =
        checked_copies.lookup(const_cast<Function*>(target)))
      {
        if(checked_copy_target(*copy, checked_copy_md) == target)
          return copy;
      }
    }

    return target->hasExactDefinition() ? target : nullptr;
  }

private:
  const Module* module = nullptr;
  WeakVH compiler_used_gv;
  size_t compiler_used_ops = 0;
  bool initialized = false;
  unsigned checked_copy_md = 0;
  unsigned version_md = 0;
  DenseMap<Function*, Function*> checked_copies;
  DenseMap<const Function*, bool> exposed_memo;

  void register_fn(const Function& F)
  {
    for(unsigned md_kind : {checked_copy_md, version_md})
    {
      if(Function* orig = checked_copy_target(F, md_kind))
        checked_copies.try_emplace(orig, const_cast<Function*>(&F));
    }
  }

  void init()
  {
    if(initialized || (module == nullptr))
      return;

    initialized = true;
    checked_copy_md = module->getMDKindID(PONY_MD_NOALLOC_CHECKED_COPY);
    version_md = module->getMDKindID(PONY_MD_NOALLOC_VERSION);

    if(for_each_compiler_used_function(*module, [&](const Function& F) {
      register_fn(F);
    }))
      return;

    for(const Function& F : *module)
      register_fn(F);
  }
};

static Constant* insert_const_aggregate_element(Constant* agg, Constant* val,
  unsigned idx)
{
  auto* st = dyn_cast<StructType>(agg->getType());

  if(st == nullptr)
    return nullptr;

  unsigned n = st->getNumElements();
  constexpr unsigned MAX_STRUCT_ELEMS = 64;

  if((idx >= n) || (n > MAX_STRUCT_ELEMS))
    return nullptr;

  SmallVector<Constant*, 8> elems;
  elems.reserve(n);
  bool has_non_undef = false;

  for(unsigned i = 0; i < n; ++i)
  {
    Constant* elem = (i == idx) ? val : agg->getAggregateElement(i);

    if(elem == nullptr)
      elem = UndefValue::get(st->getElementType(i));

    if(!isa<UndefValue>(elem))
      has_non_undef = true;

    elems.push_back(elem);
  }

  return has_non_undef ? ConstantStruct::get(st, elems) :
    static_cast<Constant*>(UndefValue::get(st));
}

constexpr unsigned MAX_EVAL_DEPTH = 16;
constexpr unsigned MAX_EVAL_STEPS = 128;
constexpr unsigned MAX_CHOICE_EVAL_STEPS = 1024;

enum class EvalMode
{
  // Follow loads, address arithmetic, aggregates, pointer casts and freezes.
  Values,
  // Also follow comparisons, selects, branches, arithmetic, other casts and
  // loads of the descriptors of new objects and constant globals.
  Choices
};

struct EvalState
{
  const EvalMode mode;
  unsigned steps = 0;
  std::unique_ptr<DominatorTree> dominators;

  bool take_step()
  {
    unsigned max_steps = (mode == EvalMode::Choices) ?
      MAX_CHOICE_EVAL_STEPS : MAX_EVAL_STEPS;
    return steps++ < max_steps;
  }

  // One evaluation stays inside one function.
  const DominatorTree& dominators_of(const Function& F)
  {
    if(!dominators)
      dominators = std::make_unique<DominatorTree>(const_cast<Function&>(F));

    assert(dominators->getRoot()->getParent() == &F);
    return *dominators;
  }
};

static Constant* eval_const_value(const Value* V,
  ArrayRef<Constant*> arg_consts, const DataLayout& DL, unsigned depth,
  EvalState& state);

// EvalMode::Values follows nothing that depends on a value whose type contains
// no pointer, so it skips those values.
static bool is_evaluated_type(Type* type, EvalMode mode)
{
  return (mode == EvalMode::Choices) || type_contains_pointer(type);
}

static Constant* eval_from_descriptors(const Instruction& inst,
  EvalState& state)
{
  return value_from_descriptors(inst, [&]() -> const DominatorTree& {
    return state.dominators_of(*inst.getFunction());
  });
}

static Constant* eval_const_icmp(const ICmpInst& cmp,
  ArrayRef<Constant*> arg_consts, const DataLayout& DL, unsigned depth,
  EvalState& state)
{
  Constant* lhs = eval_const_value(cmp.getOperand(0), arg_consts, DL,
    depth + 1, state);
  Constant* rhs = eval_const_value(cmp.getOperand(1), arg_consts, DL,
    depth + 1, state);

  if(rhs == nullptr)
    return nullptr;

  const Value* tested = (lhs != nullptr) ? lhs : cmp.getOperand(0);

  if(is_tag_test_of_object(cmp.getPredicate(), tested, rhs, DL))
    return ConstantInt::getFalse(cmp.getType());

  if(lhs == nullptr)
    return eval_from_descriptors(cmp, state);

  Constant* folded = ConstantFoldCompareInstOperands(cmp.getPredicate(), lhs,
    rhs, DL);
  return isa_and_nonnull<ConstantInt>(folded) ? folded : nullptr;
}

// The edges into the block end that a function can't take when its arguments
// have the values in arg_consts. start has to dominate end.
class DeadEdges
{
public:
  DeadEdges(const BasicBlock* start, const BasicBlock* end,
    ArrayRef<Constant*> arg_consts, const DataLayout& DL, unsigned depth,
    EvalState& state) :
    start(start), end(end), arg_consts(arg_consts), DL(DL), depth(depth),
    state(state)
  {}

  bool is_dead(const BasicBlock* pred)
  {
    if(!searched)
    {
      searched = true;
      finished = find_live_preds();
    }

    return finished && !live_preds.contains(pred);
  }

private:
  const BasicBlock* start;
  const BasicBlock* end;
  ArrayRef<Constant*> arg_consts;
  const DataLayout& DL;
  unsigned depth;
  EvalState& state;
  bool searched = false;
  bool finished = false;
  SmallPtrSet<const BasicBlock*, 8> live_preds;

  // Returns false if it runs out of steps.
  bool find_live_preds()
  {
    // Only the blocks between start and end matter.
    SmallPtrSet<const BasicBlock*, 16> between;
    SmallVector<const BasicBlock*, 16> worklist{end};

    while(!worklist.empty())
    {
      for(const BasicBlock* pred : predecessors(worklist.pop_back_val()))
      {
        if(!between.insert(pred).second)
          continue;

        if(!state.take_step())
          return false;

        if(pred != start)
          worklist.push_back(pred);
      }
    }

    SmallPtrSet<const BasicBlock*, 16> live{start};
    worklist.push_back(start);

    while(!worklist.empty())
    {
      const BasicBlock* block = worklist.pop_back_val();
      const BasicBlock* taken = only_successor(*block);

      for(const BasicBlock* succ : successors(block))
      {
        if((taken != nullptr) && (succ != taken))
          continue;

        if(succ == end)
          live_preds.insert(block);

        if(between.contains(succ) && live.insert(succ).second)
          worklist.push_back(succ);
      }
    }

    return true;
  }

  ConstantInt* eval_condition(const Value* condition)
  {
    return dyn_cast_or_null<ConstantInt>(eval_const_value(condition,
      arg_consts, DL, depth + 1, state));
  }

  const BasicBlock* only_successor(const BasicBlock& block)
  {
    const Instruction* term = block.getTerminator();

    if(const auto* br = dyn_cast<CondBrInst>(term))
    {
      if(ConstantInt* cond = eval_condition(br->getCondition()))
        return br->getSuccessor(cond->isZero() ? 1 : 0);
    }
    else if(const auto* sw = dyn_cast<SwitchInst>(term))
    {
      if(ConstantInt* cond = eval_condition(sw->getCondition()))
        return sw->findCaseValue(cond)->getCaseSuccessor();
    }

    return nullptr;
  }
};

static Constant* eval_const_phi(const PHINode& phi,
  ArrayRef<Constant*> arg_consts, const DataLayout& DL, unsigned depth,
  EvalState& state)
{
  SmallVector<Constant*, 4> values;
  Constant* known = nullptr;
  bool known_agree = true;

  for(const Value* incoming : phi.incoming_values())
  {
    Constant* value = eval_const_value(incoming, arg_consts, DL, depth + 1,
      state);
    values.push_back(value);

    if(value == nullptr)
      continue;

    known_agree &= (known == nullptr) || (value == known);
    known = value;
  }

  if(known_agree && !is_contained(values, nullptr))
    return known;

  // Every path to the phi goes through its block's immediate dominator, so the
  // branches before that don't matter. Leaving them out also gives the same
  // result before and after the function is inlined into another one.
  const BasicBlock* block = phi.getParent();
  const auto* node = state.dominators_of(*block->getParent()).getNode(block);

  if((node == nullptr) || (node->getIDom() == nullptr))
    return nullptr;

  DeadEdges edges(node->getIDom()->getBlock(), block, arg_consts, DL, depth,
    state);
  Constant* result = nullptr;

  for(unsigned i = 0, e = phi.getNumIncomingValues(); i < e; ++i)
  {
    Constant* value = values[i];

    if(((value == nullptr) || !known_agree) &&
      edges.is_dead(phi.getIncomingBlock(i)))
      continue;

    if((value == nullptr) || ((result != nullptr) && (value != result)))
      return nullptr;

    result = value;
  }

  return result;
}

// Evaluates the instructions that only EvalMode::Choices follows.
static Constant* eval_const_choice(const Instruction& inst,
  ArrayRef<Constant*> arg_consts, const DataLayout& DL, unsigned depth,
  EvalState& state)
{
  if(const auto* cmp = dyn_cast<ICmpInst>(&inst))
    return eval_const_icmp(*cmp, arg_consts, DL, depth, state);

  if(const auto* phi = dyn_cast<PHINode>(&inst))
    return eval_const_phi(*phi, arg_consts, DL, depth, state);

  if(const auto* sel = dyn_cast<SelectInst>(&inst))
  {
    auto eval = [&](const Value* value) {
      return eval_const_value(value, arg_consts, DL, depth + 1, state);
    };

    if(auto* cond = dyn_cast_or_null<ConstantInt>(eval(sel->getCondition())))
      return eval(cond->isZero() ? sel->getFalseValue() : sel->getTrueValue());

    Constant* value = eval(sel->getTrueValue());
    return ((value != nullptr) && (value == eval(sel->getFalseValue()))) ?
      value : nullptr;
  }

  // Folding a floating-point operation can give a different result than running
  // it.
  if((!isa<CastInst>(inst) && !isa<BinaryOperator>(inst)) ||
    inst.getType()->isFPOrFPVectorTy())
    return nullptr;

  SmallVector<Constant*, 2> ops;

  for(const Value* op : inst.operands())
  {
    Constant* value = eval_const_value(op, arg_consts, DL, depth + 1, state);

    // A truncation to one bit can be a test of the lowest bit that InstCombine
    // rewrote.
    if(value == nullptr)
      return (isa<TruncInst>(inst) && inst.getType()->isIntegerTy(1)) ?
        eval_from_descriptors(inst, state) : nullptr;

    ops.push_back(value);
  }

  Constant* folded = ConstantFoldInstOperands(&inst, ops, DL);
  return ((folded != nullptr) && !isa<UndefValue>(folded)) ? folded : nullptr;
}

// Returns nullptr if it can't replace the element.
static Constant* insert_const_at(Constant* agg, Constant* value,
  ArrayRef<unsigned> indices)
{
  if(indices.size() > 1)
  {
    Constant* element = agg->getAggregateElement(indices[0]);
    value = (element != nullptr) ?
      insert_const_at(element, value, indices.drop_front()) : nullptr;
  }

  return (value != nullptr) ?
    insert_const_aggregate_element(agg, value, indices[0]) : nullptr;
}

static Constant* eval_const_value(const Value* V,
  ArrayRef<Constant*> arg_consts, const DataLayout& DL, unsigned depth,
  EvalState& state)
{
  if((V == nullptr) || (depth >= MAX_EVAL_DEPTH) || !state.take_step())
    return nullptr;

  if(const auto* C = dyn_cast<Constant>(V))
    return isa<UndefValue>(C) ? nullptr : const_cast<Constant*>(C);

  if(const auto* arg = dyn_cast<Argument>(V))
    return (arg->getArgNo() < arg_consts.size()) ?
      arg_consts[arg->getArgNo()] : nullptr;

  if(isa<BitCastInst>(V) || isa<AddrSpaceCastInst>(V) || isa<FreezeInst>(V))
  {
    const auto* inst = cast<Instruction>(V);
    Constant* op = eval_const_value(inst->getOperand(0), arg_consts, DL,
      depth + 1, state);

    if(op == nullptr)
      return nullptr;

    if(isa<FreezeInst>(V) && (op->getType()->isAggregateType() ||
      !isGuaranteedNotToBeUndefOrPoison(op)))
      return nullptr;

    if(op->getType() == inst->getType())
      return op;

    Constant* folded = ConstantFoldCastOperand(inst->getOpcode(), op,
      inst->getType(), DL);
    return ((folded != nullptr) && !isa<UndefValue>(folded)) ? folded : nullptr;
  }

  if(const auto* ext = dyn_cast<ExtractValueInst>(V))
  {
    // EvalMode::Values relies on LLVM to fold the extract, and LLVM's
    // simplifyExtractValueInst doesn't fold all multi-index extracts from
    // non-Constant aggregates.
    if((state.mode == EvalMode::Values) && (ext->getNumIndices() != 1) &&
      !isa<Constant>(ext->getAggregateOperand()))
      return nullptr;

    Constant* agg = eval_const_value(ext->getAggregateOperand(), arg_consts,
      DL, depth + 1, state);

    for(unsigned idx : ext->indices())
    {
      if(agg == nullptr)
        return nullptr;

      agg = agg->getAggregateElement(idx);

      if((agg == nullptr) || isa<UndefValue>(agg))
        return nullptr;
    }

    return agg;
  }

  if(const auto* ins = dyn_cast<InsertValueInst>(V))
  {
    if(((state.mode == EvalMode::Values) && (ins->getNumIndices() != 1)) ||
      !is_evaluated_type(ins->getType(), state.mode))
      return nullptr;

    Constant* agg = eval_const_value(ins->getAggregateOperand(), arg_consts,
      DL, depth + 1, state);
    const Value* val_op = ins->getInsertedValueOperand();
    Constant* val = is_evaluated_type(val_op->getType(), state.mode) ?
      eval_const_value(val_op, arg_consts, DL, depth + 1, state) : nullptr;

    if((agg == nullptr) && (val == nullptr))
      return nullptr;

    if(agg == nullptr)
      agg = UndefValue::get(ins->getAggregateOperand()->getType());

    if(val == nullptr)
      val = UndefValue::get(val_op->getType());

    Constant* res = insert_const_at(agg, val, ins->getIndices());
    return ((res != nullptr) && !isa<UndefValue>(res)) ? res : nullptr;
  }

  if(const auto* gep = dyn_cast<GetElementPtrInst>(V))
  {
    if(!gep->hasAllConstantIndices())
      return nullptr;

    Constant* ptr_c = eval_const_value(gep->getPointerOperand(), arg_consts,
      DL, depth + 1, state);

    if(ptr_c == nullptr)
      return nullptr;

    SmallVector<Constant*, 4> ops;
    ops.reserve(gep->getNumOperands());
    ops.push_back(ptr_c);

    for(const Value* idx : gep->indices())
    {
      const auto* idx_c = dyn_cast<ConstantInt>(idx);

      if(idx_c == nullptr)
        return nullptr;

      ops.push_back(const_cast<ConstantInt*>(idx_c));
    }

    Constant* folded = ConstantFoldInstOperands(gep, ops, DL);
    return ((folded != nullptr) && !isa<UndefValue>(folded)) ? folded : nullptr;
  }

  if(const auto* load = dyn_cast<LoadInst>(V))
  {
    if(!load->isUnordered())
      return nullptr;

    if(state.mode == EvalMode::Choices)
    {
      if(Constant* value = eval_from_descriptors(*load, state))
        return value;
    }

    const Value* ptr = load->getPointerOperand();
    APInt offset(DL.getIndexTypeSizeInBits(ptr->getType()), 0);
    const Value* base = ptr->stripAndAccumulateConstantOffsets(DL, offset,
      /*AllowNonInbounds=*/true);
    Constant* base_const = eval_const_value(base, arg_consts, DL, depth + 1,
      state);

    if((base_const == nullptr) || !base_const->getType()->isPointerTy() ||
      (DL.getIndexTypeSizeInBits(base_const->getType()) !=
        offset.getBitWidth()))
      return nullptr;

    Constant* folded = ConstantFoldLoadFromConstPtr(base_const,
      load->getType(), offset, DL);
    return ((folded != nullptr) && !isa<UndefValue>(folded)) ? folded : nullptr;
  }

  const auto* inst = dyn_cast<Instruction>(V);
  return ((inst != nullptr) && (state.mode == EvalMode::Choices)) ?
    eval_const_choice(*inst, arg_consts, DL, depth, state) : nullptr;
}

static void eval_call_arg_consts(const CallBase& cb,
  const Function& target_fn, ArrayRef<Constant*> caller_consts,
  const DataLayout& DL, EvalMode mode, SmallVectorImpl<Constant*>& out)
{
  out.clear();

  if(cb.arg_size() != target_fn.arg_size())
    return;

  bool has_any = false;
  out.reserve(cb.arg_size());

  for(unsigned i = 0, e = cb.arg_size(); i < e; ++i)
  {
    Type* param_ty = target_fn.getArg(i)->getType();

    if(!is_evaluated_type(param_ty, mode))
    {
      out.push_back(nullptr);
      continue;
    }

    EvalState state{mode};
    Constant* c = eval_const_value(cb.getArgOperand(i), caller_consts, DL, 0,
      state);

    if((c != nullptr) && (c->getType() == param_ty))
    {
      out.push_back(c);
      has_any = true;
    }
    else
    {
      out.push_back(nullptr);
    }
  }

  if(!has_any)
    out.clear();
}

constexpr unsigned MAX_INLINE_CALLEE_INSTS = 2000;

static unsigned count_callee_insts(const Function& callee,
  unsigned max_insts)
{
  unsigned count = 0;

  for(const BasicBlock& bb : callee)
  {
    count += bb.size();

    if(count > max_insts)
      return max_insts + 1;
  }

  return count;
}

static bool md_contains_function(const MDNode* md, const Function* callee)
{
  if(md == nullptr)
    return false;

  for(const MDOperand& op : md->operands())
  {
    if(auto* vam = dyn_cast_or_null<ValueAsMetadata>(op.get()))
    {
      if(vam->getValue() == callee)
        return true;
    }
  }

  return false;
}

static bool has_inline_history_cycle(const CallBase& call,
  const Function* callee)
{
  return md_contains_function(call.getMetadata(LLVMContext::MD_inline_history),
    callee);
}

enum class TargetReachResolution
{
  Held,
  StripOnly,
  ReleaseAndInline
};

static Function* resolve_const_indirect_callee(const CallBase& cb,
  ArrayRef<Constant*> arg_consts, const DataLayout& DL, EvalMode mode)
{
  EvalState state{mode};
  Constant* c = eval_const_value(cb.getCalledOperand(), arg_consts, DL, 0,
    state);

  if(c == nullptr)
    return nullptr;

  auto* target = dyn_cast<Function>(c->stripPointerCasts());

  if((target == nullptr) || (target->getParent() != cb.getModule()) ||
    target->isIntrinsic() ||
    (target->getType() != cb.getCalledOperand()->getType()))
    return nullptr;

  return target;
}

// Whether the second stage finds a target for one of callee's own indirect
// calls that the first stage doesn't find in callee. arg_consts has the values
// of callee's arguments.
static bool resolves_indirect_call(const Function& callee,
  ArrayRef<Constant*> arg_consts, const DataLayout& DL)
{
  return any_of(instructions(callee), [&](const Instruction& inst) {
    const auto* cb = dyn_cast<CallBase>(&inst);
    return (cb != nullptr) && !cb->isInlineAsm() &&
      (called_function(*cb) == nullptr) &&
      (resolve_const_indirect_callee(*cb, {}, DL,
        EvalMode::Values) == nullptr) &&
      (resolve_const_indirect_callee(*cb, arg_consts, DL,
        EvalMode::Choices) != nullptr);
  });
}

// Whether InlineHeldCheckedTargets can inline this call to callee once the call
// has no PONY_ATTR_TARGET_REACH_NOINLINE.
static bool is_unmarked_inline_callee(const CallBase& call,
  const Function& callee, const Function& caller)
{
  return !callee.hasFnAttribute(Attribute::NoInline) &&
    is_inlineable_target_reach_callee(call, &callee, &caller);
}

// The operand of PONY_MD_SECOND_STAGE, or nullopt if F doesn't have it.
static std::optional<unsigned> second_stage_insts(const Function& F)
{
  const MDNode* node = F.getMetadata(PONY_MD_SECOND_STAGE);

  if(node == nullptr)
    return std::nullopt;

  return static_cast<unsigned>(
    mdconst::extract<ConstantInt>(node->getOperand(0))->getZExtValue());
}

// Whether InlineHeldCheckedTargets can inline a call to callee so that the
// constants that the call passes make an indirect call in callee direct.
static bool inlines_for_constants(const CallBase& call, const Function& callee,
  const Function& caller, ArrayRef<Constant*> callee_consts,
  const DataLayout& DL)
{
  return !has_callsite_noinline(call) &&
    is_unmarked_inline_callee(call, callee, caller) &&
    resolves_indirect_call(callee, callee_consts, DL);
}

// Whether HeapToStack leaves an object on the heap if its address is in the
// element at path in this argument, or in an element inside that one.
static bool captures_element(const CallBase& call, const Function* callee,
  unsigned arg_i, Type* type, SmallVectorImpl<unsigned>& path,
  const CaptureBodyResolver& resolver)
{
  if(type->isPointerTy())
    return callCapturesArg(call, callee, arg_i, path, resolver);

  if(!type->isStructTy())
    return false;

  for(unsigned i = 0, e = type->getStructNumElements(); i < e; ++i)
  {
    path.push_back(i);
    bool captures = captures_element(call, callee, arg_i,
      type->getStructElementType(i), path, resolver);
    path.pop_back();

    if(captures)
      return true;
  }

  return false;
}

// Whether this call can be the reason that HeapToStack left an object of the
// caller on the heap.
static bool keeps_new_object(const CallBase& call,
  const CaptureBodyResolver& resolver)
{
  for(unsigned i = 0, e = call.arg_size(); i < e; ++i)
  {
    const Value* arg = call.getArgOperand(i);
    SmallVector<unsigned, 4> path;

    if((classify_arg_pointer_origin(arg).origin ==
        ArgPointerOrigin::FromLocalHeapAlloc) &&
      captures_element(call, call.getCalledFunction(), i, arg->getType(), path,
        resolver))
      return true;
  }

  return false;
}

// Replaces the arguments that evaluate to a constant with it, so that code
// inlined from the callee has the same constants to work with as an analysis of
// the callee. Returns whether it replaced any.
static bool replace_constant_args(CallBase& call)
{
  bool changed = false;
  const DataLayout& DL = call.getModule()->getDataLayout();

  for(Use& arg : call.args())
  {
    // Evaluating an aggregate can leave some of its elements out.
    if(isa<Constant>(arg) || arg->getType()->isAggregateType())
      continue;

    EvalState state{EvalMode::Choices};

    if(Constant* value = eval_const_value(arg, {}, DL, 0, state))
    {
      arg.set(value);
      changed = true;
    }
  }

  return changed;
}

static bool devirtualize_constant_indirect_calls(Function& F, EvalMode mode,
  function_ref<bool(const CallBase&)> is_wanted = nullptr)
{
  bool changed = false;
  const DataLayout& DL = F.getParent()->getDataLayout();

  for(Instruction& inst : instructions(F))
  {
    auto* cb = dyn_cast<CallBase>(&inst);

    if((cb == nullptr) || cb->isInlineAsm() ||
      (called_function(*cb) != nullptr) ||
      (is_wanted && !is_wanted(*cb)))
      continue;

    if(Function* target = resolve_const_indirect_callee(*cb, {}, DL, mode))
    {
      cb->setCalledOperand(target);
      changed = true;
    }
  }

  return changed;
}

using Stage = InlineHeldCheckedTargets::Stage;

// Classifies a PONY_ATTR_TARGET_REACH_NOINLINE call to an inlineable callee in
// a checked function:
// - StripOnly: the callee reaches no recorded calls, disallowed calls, or
//   indirect calls that can run a \noalloc\ function, so stripping the hold
//   is safe without argument specialization.
// - ReleaseAndInline: allow_inline_release is true, the root call fits within
//   the inline budget and history, no inlined heap allocation combines with a
//   marked call skipped after a recorded call (marked non-stale direct calls,
//   marked recorded calls resolved to \noalloc\ targets, and marked
//   PONY_ATTR_NOALLOC indirect calls), and every reachable recorded call,
//   indirect call that can run a \noalloc\ function, and non-skipped marked
//   call resolves to a generated non-PONY_ATTR_NEEDS_FFI target (an inlineable
//   definition for non-skipped marked calls).
// - Held: otherwise keep the hold.
//
// The second stage also keeps the hold if the inlined code allocates an object
// and also passes an argument that isn't a constant to a call that can keep it
// (uninlined_call_keeps_arg). The argument doesn't have to be the allocated
// object. In the second stage, targets can also resolve through comparisons,
// branches and arithmetic on constants, through loads of the descriptors of new
// objects and constant globals, and through the calls that
// InlineHeldCheckedTargets inlines after it releases this one.
class TargetReachAnalyzer
{
public:
  TargetReachAnalyzer(const CallBase& root_call,
    function_ref<const Function*(const Function*)> resolve_target_body,
    const CaptureBodyResolver& capture_resolver,
    function_ref<std::optional<unsigned>(const Function*)> get_callee_insts,
    unsigned cur_inlines, unsigned cur_inlined_insts, unsigned max_inlines,
    unsigned max_inlined_insts, bool allow_inline_release,
    Stage stage) :
    root_call(root_call),
    root_fn(root_call.getFunction()),
    resolve_target_body(resolve_target_body),
    capture_resolver(capture_resolver),
    get_callee_insts(get_callee_insts),
    DL(root_call.getDataLayout()),
    cur_inlines(cur_inlines),
    cur_inlined_insts(cur_inlined_insts),
    max_inlines(max_inlines),
    max_inlined_insts(max_inlined_insts),
    allow_inline_release(allow_inline_release),
    stage(stage)
  {}

  bool visited_root() const { return visited_root_fn; }

  TargetReachResolution run()
  {
    const Function* root_callee = root_call.getCalledFunction();

    if(!is_inlineable_target_reach_callee(root_call, root_callee, root_fn))
      return TargetReachResolution::Held;

    SmallVector<Constant*, 8> init_consts;
    const MDNode* root_hist =
      root_call.getMetadata(LLVMContext::MD_inline_history);
    can_inline_root = allow_inline_release;

    if(can_inline_root)
    {
      eval_call_arg_consts(root_call, *root_callee, {}, DL,
        stage_eval_mode(), init_consts);
      can_inline_root = !md_contains_function(root_hist, root_callee) &&
        reserve_inline_budget(root_callee);

      if(!can_inline_root)
        init_consts.clear();
    }

    CheckSummary root_summary;
    InlineEntry root_entry = can_inline_root ?
      InlineEntry::required(root_hist) : InlineEntry::none();

    if(!check_fn(root_callee, init_consts, /*after_recorded=*/false,
      /*recorded_hops=*/0, /*depth=*/0, root_entry, root_summary))
      return TargetReachResolution::Held;

    if(root_summary.saw_inlined_alloc && root_summary.saw_after_recorded_tr)
      return TargetReachResolution::Held;

    // The object that saw_kept_arg is about can be one that the inlined code
    // allocates. HeapToStack would then leave it on the heap in root_fn, even
    // if it's on the stack in the module that defines the inlined function. The
    // first stage releases the call anyway. A literal argument can make the
    // code that allocates unreachable, and this analysis doesn't see that.
    if(root_summary.saw_inlined_alloc && root_summary.saw_kept_arg)
      return TargetReachResolution::Held;

    if(!root_summary.needs_inline_release)
      return root_summary.saw_disallowed ? TargetReachResolution::Held :
        TargetReachResolution::StripOnly;

    return can_inline_root ? TargetReachResolution::ReleaseAndInline :
      TargetReachResolution::Held;
  }

  // Whether an analysis that reaches root_fn before a recorded call can go past
  // the root call while that call is held. After a recorded call, it always
  // can. root_fn is user-noinline, so the analysis knows no constants in it.
  bool goes_past_root()
  {
    can_inline_root = allow_inline_release;
    CheckSummary summary;
    return check_fn(root_call.getCalledFunction(), {},
      /*after_recorded=*/false, /*recorded_hops=*/0, /*depth=*/0,
      InlineEntry::none(), summary);
  }

private:
  static constexpr unsigned MAX_STEPS = 512;
  static constexpr unsigned MAX_DEPTH = 8;
  // Upper bound per released call matching LLVM's default MaxDevirtIterations
  // for DevirtSCCRepeatedPass (CGSCCUpdateResult does not expose prior
  // iterations).
  static constexpr unsigned MAX_DEVIRT_HOPS = 4;

  struct InlineEntry
  {
    enum class Kind
    {
      None,
      Optional,
      Required
    };

    Kind kind = Kind::None;
    const MDNode* history = nullptr;

    static InlineEntry none() { return {}; }
    static InlineEntry optional(const MDNode* hist)
    {
      return {Kind::Optional, hist};
    }
    static InlineEntry required(const MDNode* hist)
    {
      return {Kind::Required, hist};
    }

    bool is_inlined() const { return kind != Kind::None; }
    bool requires_inline() const { return kind == Kind::Required; }
  };

  struct CheckSummary
  {
    bool needs_inline_release = false;
    bool hit_cycle = false;
    bool visited_root = false;
    bool saw_disallowed = false;
    bool saw_inlined_alloc = false;
    bool saw_kept_arg = false;
    bool saw_after_recorded_tr = false;
    SmallVector<const Function*, 4> inlined_fns;

    void add_inlined(const Function* fn)
    {
      if(!is_contained(inlined_fns, fn))
        inlined_fns.push_back(fn);
    }

    void merge(const CheckSummary& other, bool can_inline_callee)
    {
      needs_inline_release |= other.needs_inline_release;
      hit_cycle |= other.hit_cycle;
      visited_root |= other.visited_root;
      saw_disallowed |= other.saw_disallowed;

      if(can_inline_callee)
      {
        saw_inlined_alloc |= other.saw_inlined_alloc;
        saw_kept_arg |= other.saw_kept_arg;
        saw_after_recorded_tr |= other.saw_after_recorded_tr;
      }

      for(const Function* fn : other.inlined_fns)
        add_inlined(fn);
    }
  };

  struct ActiveFrame
  {
    const Function* fn;
    SmallVector<Constant*, 8> consts;
    bool after_recorded;
    unsigned recorded_hops;
    InlineEntry entry;
  };

  struct ActiveFrameGuard
  {
    SmallVectorImpl<ActiveFrame>& stack;
    ~ActiveFrameGuard() { stack.pop_back(); }
  };

  struct VerifiedState
  {
    const Function* fn;
    SmallVector<Constant*, 8> consts;
    bool inlined;
    bool after_recorded;
    unsigned recorded_hops;
    unsigned depth;
    unsigned inlines_used;
    unsigned insts_used;
    CheckSummary summary;
  };

  enum class StepMode
  {
    NeverInlined,
    NotInlined,
    OptionalInline,
    OptionalInlinePropagate,
    RequireInlinePropagate
  };

  struct StepOptions
  {
    StepMode mode;
    bool after_recorded;
    unsigned recorded_hops;
    unsigned depth;
  };

  const CallBase& root_call;
  const Function* root_fn;
  function_ref<const Function*(const Function*)> resolve_target_body;
  CaptureBodyResolver capture_resolver;
  function_ref<std::optional<unsigned>(const Function*)> get_callee_insts;
  const DataLayout& DL;
  unsigned cur_inlines;
  unsigned cur_inlined_insts;
  unsigned max_inlines;
  unsigned max_inlined_insts;
  const bool allow_inline_release;
  const Stage stage;
  bool can_inline_root = false;
  unsigned pending_inlines = 0;
  unsigned pending_insts = 0;
  unsigned steps = 0;
  bool visited_root_fn = false;
  SmallVector<ActiveFrame, MAX_DEPTH> active_stack;
  SmallVector<VerifiedState, 16> verified_states;

  bool caller_inlined() const
  {
    return !active_stack.empty() && active_stack.back().entry.is_inlined();
  }

  EvalMode stage_eval_mode() const
  {
    return (stage == Stage::Second) ? EvalMode::Choices : EvalMode::Values;
  }

  // The pass only makes calls direct in the function that it inlines into.
  EvalMode eval_mode() const
  {
    return caller_inlined() ? stage_eval_mode() : EvalMode::Values;
  }

  bool reserve_inline_budget(const Function* callee)
  {
    std::optional<unsigned> insts = get_callee_insts(callee);

    if(!insts)
      return false;

    if((cur_inlines + pending_inlines >= max_inlines) ||
      (cur_inlined_insts + pending_insts + *insts > max_inlined_insts))
      return false;

    pending_inlines++;
    pending_insts += *insts;
    return true;
  }

  const Function* resolve_indirect_callee(const CallBase& cb,
    ArrayRef<Constant*> arg_consts) const
  {
    return resolve_const_indirect_callee(cb, arg_consts, DL, eval_mode());
  }

  bool is_blocked_by_active_history(const Function* fn) const
  {
    for(const ActiveFrame& frame : active_stack)
    {
      if(!frame.entry.is_inlined())
        continue;

      if((frame.fn == fn) || md_contains_function(frame.entry.history, fn))
        return true;
    }

    return false;
  }

  bool step(const CallBase& cb, const Function* next_fn,
    ArrayRef<Constant*> arg_consts, const StepOptions& opts,
    CheckSummary& summary)
  {
    bool try_inline = (opts.mode == StepMode::OptionalInline) ||
      (opts.mode == StepMode::OptionalInlinePropagate) ||
      (opts.mode == StepMode::RequireInlinePropagate);
    bool propagate_consts =
      (opts.mode == StepMode::OptionalInlinePropagate) ||
      (opts.mode == StepMode::RequireInlinePropagate);
    bool require_inline = (opts.mode == StepMode::RequireInlinePropagate);
    bool can_inline_callee = (opts.mode != StepMode::NeverInlined);

    SmallVector<Constant*, 8> next_consts;
    InlineEntry entry = InlineEntry::none();

    if(try_inline)
    {
      if(propagate_consts)
        eval_call_arg_consts(cb, *next_fn, arg_consts, DL, eval_mode(),
          next_consts);

      bool blocked_by_active = is_blocked_by_active_history(next_fn);
      bool blocked = blocked_by_active ||
        has_inline_history_cycle(cb, next_fn) ||
        !reserve_inline_budget(next_fn);

      if(blocked)
      {
        if(require_inline)
          return false;

        if(blocked_by_active)
          summary.hit_cycle = true;

        next_consts.clear();
      }
      else
      {
        const MDNode* hist = cb.getMetadata(LLVMContext::MD_inline_history);
        entry = require_inline ? InlineEntry::required(hist) :
          InlineEntry::optional(hist);
        summary.add_inlined(next_fn);
      }
    }

    CheckSummary child;
    bool ok = check_fn(next_fn, next_consts, opts.after_recorded,
      opts.recorded_hops, opts.depth, entry, child);
    summary.merge(child, can_inline_callee);
    return ok;
  }

  // Whether InlineHeldCheckedTargets inlines this call after it inlined the
  // function that contains it.
  bool pass_inlines_call(const CallBase& cb, const Function& callee,
    ArrayRef<Constant*> arg_consts)
  {
    if(!caller_inlined() || (cb.getFunctionType() != callee.getFunctionType()))
      return false;

    if(callee.hasFnAttribute(PONY_ATTR_HELD_CHECKED))
      return true;

    if(has_target_reach_noinline(cb))
    {
      // The pass strips a stale marker and then inlines the call. The first
      // stage doesn't count on that. If it did, it could release more calls,
      // and the caller could become too large for LLVM to inline.
      return (stage == Stage::Second) &&
        is_stale_target_reach_callee(cb, callee) &&
        is_unmarked_inline_callee(cb, callee, *root_fn);
    }

    if((stage == Stage::First) || !get_callee_insts(&callee))
      return false;

    SmallVector<Constant*, 8> callee_consts;
    eval_call_arg_consts(cb, callee, arg_consts, DL, eval_mode(),
      callee_consts);
    return inlines_for_constants(cb, callee, *root_fn, callee_consts, DL);
  }

  // Whether this call can't be inlined, and makes HeapToStack leave an object
  // on the heap if one of the arguments is a new object. A call doesn't count
  // if its target isn't known or isn't generated by ponyc, or if the target is
  // only too large to inline.
  bool uninlined_call_keeps_arg(const CallBase& cb,
    ArrayRef<Constant*> arg_consts) const
  {
    const Function* target = called_function(cb);

    if((target == nullptr) && !cb.isInlineAsm())
      target = resolve_indirect_callee(cb, arg_consts);

    if((target == nullptr) || target->isIntrinsic() ||
      !target->hasFnAttribute(PONY_ATTR_GENERATED))
      return false;

    bool call_noinline = has_callsite_noinline(cb) &&
      !has_target_reach_noinline(cb);

    if(!call_noinline && !is_user_noinline(*target) &&
      !target->isDeclaration())
      return false;

    for(unsigned i = 0, e = cb.arg_size(); i < e; ++i)
    {
      const Value* arg = cb.getArgOperand(i);
      SmallVector<unsigned, 4> path;

      if(!isa<Constant>(arg) && captures_element(cb, target, i,
        arg->getType(), path, capture_resolver))
        return true;
    }

    return false;
  }

  bool step_resolved_target_body(const CallBase& cb, const Function* target,
    ArrayRef<Constant*> arg_consts, bool next_after_recorded,
    unsigned next_hops, unsigned depth, CheckSummary& summary)
  {
    const Function* body = resolve_target_body(target);

    if((body == nullptr) || body->isIntrinsic() ||
      !body->hasFnAttribute(PONY_ATTR_GENERATED))
      return false;

    summary.needs_inline_release = true;
    bool can_inline = !target->isDeclaration() && !is_user_noinline(*target) &&
      (!has_callsite_noinline(cb) || has_target_reach_noinline(cb));
    bool pass_inlines = can_inline && (body == target) &&
      pass_inlines_call(cb, *body, arg_consts);
    StepMode mode = StepMode::NeverInlined;

    if(pass_inlines)
      mode = (next_hops < MAX_DEVIRT_HOPS) ?
        StepMode::OptionalInlinePropagate : StepMode::OptionalInline;
    else if(can_inline)
      mode = StepMode::NotInlined;

    return step(cb, body, arg_consts, {mode, next_after_recorded,
      next_hops, depth + 1}, summary);
  }

  bool check_recorded_call(const CallBase& cb, ArrayRef<Constant*> arg_consts,
    bool after_recorded, unsigned recorded_hops, unsigned depth,
    CheckSummary& summary)
  {
    const Function* direct_target = called_function(cb);

    if((direct_target != nullptr) &&
      direct_target->hasFnAttribute(PONY_ATTR_NOALLOC))
    {
      if(direct_target->hasFnAttribute(PONY_ATTR_NEEDS_FFI) ||
        direct_target->isIntrinsic() ||
        !direct_target->hasFnAttribute(PONY_ATTR_GENERATED))
        return false;

      return check_direct_call(cb, direct_target, arg_consts, after_recorded,
        recorded_hops, depth, summary);
    }

    if(!can_inline_root)
      return false;

    const Function* target = (direct_target != nullptr) ?
      direct_target : resolve_indirect_callee(cb, arg_consts);

    if((target == nullptr) || target->hasFnAttribute(PONY_ATTR_NEEDS_FFI))
      return false;

    unsigned next_hops = (direct_target == nullptr) ?
      (recorded_hops + 1) : recorded_hops;

    if((direct_target == nullptr) && (next_hops > MAX_DEVIRT_HOPS))
      return false;

    if(target->hasFnAttribute(PONY_ATTR_NOALLOC))
    {
      if(target->isIntrinsic() || !target->hasFnAttribute(PONY_ATTR_GENERATED))
        return false;

      summary.needs_inline_release = true;
      bool call_noinline = has_callsite_noinline(cb) &&
        !has_target_reach_noinline(cb);

      if(call_noinline || is_user_noinline(*target))
        return true;

      if(has_target_reach_noinline(cb))
      {
        if(after_recorded)
        {
          summary.saw_after_recorded_tr = true;
          return true;
        }

        if(!caller_inlined() || target->isDeclaration() ||
          !is_inlineable_target_reach_callee(cb, target, root_fn) ||
          (next_hops >= MAX_DEVIRT_HOPS))
          return false;

        return step(cb, target, arg_consts, {StepMode::RequireInlinePropagate,
          /*after_recorded=*/false, next_hops, depth + 1}, summary);
      }

      if(target->isDeclaration())
        return true;

      StepMode mode = StepMode::NotInlined;

      if(pass_inlines_call(cb, *target, arg_consts))
        mode = (next_hops < MAX_DEVIRT_HOPS) ?
          StepMode::OptionalInlinePropagate : StepMode::OptionalInline;

      return step(cb, target, arg_consts, {mode, /*after_recorded=*/true,
        next_hops, depth + 1}, summary);
    }

    return step_resolved_target_body(cb, target, arg_consts,
      /*next_after_recorded=*/true, next_hops, depth, summary);
  }

  bool check_direct_call(const CallBase& cb, const Function* callee,
    ArrayRef<Constant*> arg_consts, bool after_recorded,
    unsigned recorded_hops, unsigned depth, CheckSummary& summary)
  {
    if(callee->isIntrinsic() || callee->hasFnAttribute(PONY_ATTR_NEEDS_FFI))
      return true;

    if(!callee->hasFnAttribute(PONY_ATTR_GENERATED))
    {
      if(RemoveNativeStoreChecksOfNewObjects::is_heap_allocation(&cb))
        summary.saw_inlined_alloc = true;

      if(is_disallowed_non_generated_call(cb, *callee))
        summary.saw_disallowed = true;

      return true;
    }

    if(callee->isDeclaration())
    {
      if(!callee->hasFnAttribute(PONY_ATTR_NOALLOC))
      {
        if(const Function* body = resolve_target_body(callee))
          return step(cb, body, arg_consts, {StepMode::NeverInlined,
            after_recorded, recorded_hops, depth + 1}, summary);

        if(!cb.hasFnAttr(PONY_ATTR_NOALLOC))
          return false;
      }

      if(has_target_reach_noinline(cb) && !is_stale_target_reach_noinline(cb))
      {
        if(!after_recorded)
          return false;

        summary.saw_after_recorded_tr = true;
      }

      return true;
    }

    bool stale_tr = is_stale_target_reach_noinline(cb);

    if(has_target_reach_noinline(cb) && !stale_tr)
    {
      if(after_recorded)
      {
        summary.saw_after_recorded_tr = true;
        return true;
      }

      if(!is_inlineable_target_reach_callee(cb, callee, root_fn))
        return false;

      StepMode mode = caller_inlined() ? StepMode::RequireInlinePropagate :
        StepMode::NotInlined;
      return step(cb, callee, arg_consts, {mode, /*after_recorded=*/false,
        recorded_hops, depth + 1}, summary);
    }

    bool call_noinline = has_callsite_noinline(cb) && !stale_tr;

    if(call_noinline || is_user_noinline(*callee))
    {
      if(callee->hasFnAttribute(PONY_ATTR_NOALLOC))
        return true;

      const Function* body = resolve_target_body(callee);

      if(body == nullptr)
        return cb.hasFnAttr(PONY_ATTR_NOALLOC);

      return step(cb, body, arg_consts, {StepMode::NeverInlined,
        after_recorded, recorded_hops, depth + 1}, summary);
    }

    if(can_inline_root && after_recorded && (recorded_hops < MAX_DEVIRT_HOPS) &&
      callee->hasFnAttribute(PONY_ATTR_NOALLOC) &&
      (cb.getFunctionType() == callee->getFunctionType()))
    {
      // Uninlined unmarked direct \noalloc\ calls after a recorded call are
      // skipped by NoAllocCheck (and ResolveCheckedCalls skips copies exposing
      // recorded or rejected calls). If InlinerPass inlines the callee into its
      // immediate caller, literal constant arguments here can fold one indirect
      // call without caller-forwarded constants or another pass.
      SmallVector<Constant*, 8> literal_consts;
      eval_call_arg_consts(cb, *callee, {}, DL, EvalMode::Values,
        literal_consts);

      if(!literal_consts.empty())
      {
        CheckSummary child;
        bool ok = check_fn(callee, literal_consts, /*after_recorded=*/true,
          /*recorded_hops=*/MAX_DEVIRT_HOPS - 1, depth + 1,
          InlineEntry::none(), child);
        summary.merge(child, /*can_inline_callee=*/true);
        return ok;
      }
    }

    const Function* body = callee->hasFnAttribute(PONY_ATTR_NOALLOC) ?
      callee : resolve_target_body(callee);

    if(body == nullptr)
      return false;

    StepMode mode = ((body == callee) &&
      pass_inlines_call(cb, *callee, arg_consts)) ?
      StepMode::OptionalInlinePropagate : StepMode::NotInlined;

    return step(cb, body, arg_consts, {mode, after_recorded, recorded_hops,
      depth + 1}, summary);
  }

  bool check_indirect_target_reach(const CallBase& cb,
    const Function* target, ArrayRef<Constant*> arg_consts,
    bool after_recorded, unsigned recorded_hops, unsigned depth,
    CheckSummary& summary)
  {
    if(!can_inline_root)
      return false;

    if((target == nullptr) || target->isIntrinsic() ||
      !target->hasFnAttribute(PONY_ATTR_GENERATED) ||
      target->hasFnAttribute(PONY_ATTR_NEEDS_FFI))
      return false;

    unsigned next_hops = recorded_hops + 1;

    if(next_hops > MAX_DEVIRT_HOPS)
      return false;

    bool has_tr = has_target_reach_noinline(cb);

    if(is_stale_target_reach_callee(cb, *target))
    {
      if(target->hasFnAttribute(PONY_ATTR_NOALLOC) ||
        (cb.hasFnAttr(PONY_ATTR_NOALLOC) &&
          (resolve_target_body(target) == nullptr)))
      {
        summary.needs_inline_release = true;
        return true;
      }

      return step_resolved_target_body(cb, target, arg_consts, after_recorded,
        next_hops, depth, summary);
    }

    if(!has_tr)
    {
      if(target->isDeclaration())
        return after_recorded;

      summary.needs_inline_release = true;
      StepMode mode = has_callsite_noinline(cb) ? StepMode::NeverInlined :
        StepMode::NotInlined;
      return step(cb, target, arg_consts, {mode, after_recorded, next_hops,
        depth + 1}, summary);
    }

    if(!caller_inlined() || target->isDeclaration() ||
      !is_inlineable_target_reach_callee(cb, target, root_fn) ||
      (next_hops >= MAX_DEVIRT_HOPS))
      return false;

    summary.needs_inline_release = true;
    return step(cb, target, arg_consts, {StepMode::RequireInlinePropagate,
      /*after_recorded=*/false, next_hops, depth + 1}, summary);
  }

  bool check_fn(const Function* fn, ArrayRef<Constant*> arg_consts,
    bool after_recorded, unsigned recorded_hops, unsigned depth,
    InlineEntry entry, CheckSummary& out_summary)
  {
    if((depth >= MAX_DEPTH) || (steps >= MAX_STEPS))
      return false;

    bool local_visited_root = (fn == root_fn);

    if(local_visited_root)
      visited_root_fn = true;

    for(const ActiveFrame& frame : active_stack)
    {
      if((frame.fn == fn) && entry.requires_inline() &&
        frame.entry.requires_inline())
        return false;

      if((frame.fn == fn) &&
        (frame.entry.is_inlined() == entry.is_inlined()) &&
        (frame.after_recorded == after_recorded) &&
        (frame.recorded_hops == recorded_hops) &&
        (ArrayRef<Constant*>(frame.consts) == arg_consts))
      {
        out_summary.hit_cycle = true;
        out_summary.visited_root |= local_visited_root;

        if(!arg_consts.empty())
        {
          return check_fn(fn, {}, after_recorded, recorded_hops,
            depth + 1, InlineEntry::none(), out_summary);
        }

        return true;
      }
    }

    auto is_blocked_for_entry = [&](const Function* inl_fn)
    {
      if(entry.is_inlined() &&
        ((inl_fn == fn) || md_contains_function(entry.history, inl_fn)))
        return true;

      return is_blocked_by_active_history(inl_fn);
    };

    for(const VerifiedState& v : verified_states)
    {
      if((v.fn == fn) &&
        (v.inlined == entry.is_inlined()) &&
        (v.after_recorded == after_recorded) &&
        (v.recorded_hops == recorded_hops) &&
        (v.depth >= depth) &&
        (ArrayRef<Constant*>(v.consts) == arg_consts))
      {
        if((cur_inlines + pending_inlines + v.inlines_used > max_inlines) ||
          (cur_inlined_insts + pending_insts + v.insts_used >
            max_inlined_insts))
          continue;

        if(any_of(v.summary.inlined_fns, is_blocked_for_entry))
          continue;

        pending_inlines += v.inlines_used;
        pending_insts += v.insts_used;
        out_summary.visited_root |= local_visited_root;
        visited_root_fn |= v.summary.visited_root;
        out_summary.merge(v.summary, /*can_inline_callee=*/true);
        return true;
      }
    }

    active_stack.push_back({fn,
      SmallVector<Constant*, 8>(arg_consts.begin(), arg_consts.end()),
      after_recorded, recorded_hops, entry});
    ActiveFrameGuard guard{active_stack};

    unsigned start_inlines = pending_inlines;
    unsigned start_insts = pending_insts;
    CheckSummary local;
    local.visited_root = local_visited_root;

    // The first stage analyzes fn as if the second stage hadn't released calls
    // in it. Otherwise it could release more calls in a caller of fn, or fewer.
    // Before a recorded call, the analysis stops at fn. It would stop at the
    // held call too, or that call can keep a new object of fn on the heap:
    // the second stage doesn't release any other call.
    std::optional<unsigned> second_stage = second_stage_insts(*fn);
    unsigned uncounted = second_stage.value_or(0);

    if((stage == Stage::First) && second_stage && !after_recorded)
      return false;

    for(const Instruction& inst : instructions(*fn))
    {
      const auto* cb = dyn_cast<CallBase>(&inst);
      bool skipped = (cb == nullptr) || ((stage == Stage::First) &&
        cb->hasFnAttr(PONY_ATTR_SECOND_STAGE_CALL));

      if(skipped && (uncounted > 0))
        uncounted--;
      else if(++steps >= MAX_STEPS)
        return false;

      if(skipped || cb->hasFnAttr(PONY_ATTR_NEEDS_FFI))
        continue;

      if((stage == Stage::Second) && !local.saw_kept_arg)
        local.saw_kept_arg = uninlined_call_keeps_arg(*cb, arg_consts);

      if(cb->hasFnAttr(PONY_ATTR_RECORDED_CALL))
      {
        if(!check_recorded_call(*cb, arg_consts, after_recorded,
          recorded_hops, depth, local))
          return false;

        continue;
      }

      if(const Function* callee = called_function(*cb))
      {
        if(!check_direct_call(*cb, callee, arg_consts, after_recorded,
          recorded_hops, depth, local))
          return false;

        continue;
      }

      if(cb->isInlineAsm())
      {
        if(!is_allowed_inline_asm(*cb))
          local.saw_disallowed = true;

        continue;
      }

      bool has_tr = has_target_reach_noinline(*cb);

      if(has_tr && after_recorded && cb->hasFnAttr(PONY_ATTR_NOALLOC))
      {
        local.saw_after_recorded_tr = true;
      }
      else if(has_tr || can_run_noalloc(*cb))
      {
        if(!can_inline_root)
          return false;

        const Function* target = resolve_indirect_callee(*cb, arg_consts);

        if(!check_indirect_target_reach(*cb, target, arg_consts,
          after_recorded, recorded_hops, depth, local))
          return false;
      }
      else if(!cb->hasFnAttr(PONY_ATTR_NOALLOC))
      {
        local.saw_disallowed = true;
      }
    }

    if(!local.hit_cycle)
    {
      verified_states.push_back({fn,
        SmallVector<Constant*, 8>(arg_consts.begin(), arg_consts.end()),
        entry.is_inlined(), after_recorded, recorded_hops, depth,
        pending_inlines - start_inlines, pending_insts - start_insts,
        local});
    }

    out_summary.merge(local, /*can_inline_callee=*/true);
    return true;
  }
};

InlineHeldCheckedTargets::InlineHeldCheckedTargets(Stage stage) :
  stage(stage)
{}
InlineHeldCheckedTargets::~InlineHeldCheckedTargets() = default;
InlineHeldCheckedTargets::InlineHeldCheckedTargets(
  InlineHeldCheckedTargets&&) noexcept = default;
InlineHeldCheckedTargets& InlineHeldCheckedTargets::operator=(
  InlineHeldCheckedTargets&&) noexcept = default;

PreservedAnalyses InlineHeldCheckedTargets::run(LazyCallGraph::SCC &C,
  CGSCCAnalysisManager &AM, LazyCallGraph &CG, CGSCCUpdateResult &UR)
{
  // An earlier pass split the SCC, so the first stage may not have visited all
  // of its functions yet. LLVM runs all of the passes on the SCC again then.
  if((stage == Stage::Second) && (UR.UpdatedC != nullptr))
    return PreservedAnalyses::all();

  SmallVector<Function*, 4> functions;
  bool has_checked = false;

  for(LazyCallGraph::Node &node : C)
  {
    Function& F = node.getFunction();

    if(F.isDeclaration() || !is_checked_only_function(F))
      continue;

    // If the second stage made F larger, LLVM could stop inlining F into its
    // callers, and their checks can depend on that inlining. LLVM never inlines
    // a user-noinline function.
    if((stage == Stage::First) || is_user_noinline(F))
    {
      functions.push_back(&F);
      has_checked = true;
    }
  }

  if(!has_checked)
    return PreservedAnalyses::all();

  auto& FAM =
    AM.getResult<FunctionAnalysisManagerCGSCCProxy>(C, CG).getManager();

  if(!copy_lookup)
    copy_lookup = std::make_unique<CheckedCopyLookup>();

  copy_lookup->bind(*functions.front()->getParent());
  copy_lookup->clear_exposed_cache();
  LazyCallGraph::SCC* FC = &C;
  bool any_changed = false;
  constexpr unsigned MAX_INLINES_PER_FN = 64;
  constexpr unsigned MAX_INLINED_INSTS_PER_FN = 8000;

  for(Function* F : functions)
  {
    LazyCallGraph::Node* FN = CG.lookup(*F);

    if((FN == nullptr) || (CG.lookupSCC(*FN) != FC))
      continue;

    unsigned inlines = 0;
    unsigned inlined_insts = 0;
    bool fn_inlined = false;
    bool fn_changed = false;
    bool fn_devirtualized = false;
    enum class CallKind
    {
      AllocReleased,
      UnmarkedInline,
      ArgReleased,
      ConstReleased,
      Failed,
      Skipped
    };

    auto is_released = [](CallKind kind)
    {
      return (kind == CallKind::AllocReleased) ||
        (kind == CallKind::ArgReleased) || (kind == CallKind::ConstReleased);
    };

    struct CallState
    {
      CallKind kind;
      unsigned inlines = 0;
      unsigned insts = 0;
    };

    DenseMap<CallBase*, CallState> call_states;
    DenseMap<const Function*, std::optional<unsigned>> callee_inst_cache;
    SmallVector<Function*, 4> inlined_callees;

    auto get_inlineable_callee_insts =
      [&](const Function* callee) -> std::optional<unsigned>
    {
      if((callee == nullptr) || (callee == F) || callee->isDeclaration())
        return std::nullopt;

      LazyCallGraph::Node* callee_node = CG.lookup(*callee);

      if((callee_node != nullptr) && (CG.lookupSCC(*callee_node) == FC) &&
        UR.InlinedInternalEdges.count({FN, FC}))
        return std::nullopt;

      auto cache_it = callee_inst_cache.find(callee);

      if(cache_it != callee_inst_cache.end())
        return cache_it->second;

      std::optional<unsigned> insts;
      unsigned n = count_callee_insts(*callee, MAX_INLINE_CALLEE_INSTS);

      if((n <= MAX_INLINE_CALLEE_INSTS) &&
        AttributeFuncs::areInlineCompatible(*F, *callee) &&
        isInlineViable(*const_cast<Function*>(callee)).isSuccess() &&
        all_defined_refs_are_descendants(*callee, CG, FC->getOuterRefSCC()))
        insts = n;

      callee_inst_cache[callee] = insts;
      return insts;
    };

    auto resolve_body = [&](const Function* target) {
      return copy_lookup->resolve_target_body(target);
    };
    auto is_unredirected_body = [&](const Function* target,
      const Function* body) {
      return copy_lookup->is_exposed_noalloc_copy(target, body);
    };
    auto resolve_unredirected_body = [&](const Function* target) {
      return copy_lookup->resolve_inspectable_noalloc_body(target);
    };
    CaptureBodyResolver capture_resolver{resolve_body, is_unredirected_body,
      resolve_unredirected_body};
    auto fn_capture_resolver = [&]() -> CaptureBodyResolver {
      if(copy_lookup->is_exposed_noalloc_copy_fn(*F))
        return CaptureBodyResolver{resolve_unredirected_body, nullptr, nullptr};

      return capture_resolver;
    };

    // HeapToStack has run before the second stage. If F still allocates an
    // object that this call can keep, only a change to F can move the object to
    // the stack. A call in code inlined from a call that this stage released
    // can need constants to resolve too.
    auto needs_second_stage = [&](const CallBase& call)
    {
      return call.hasFnAttr(PONY_ATTR_SECOND_STAGE_CALL) ||
        keeps_new_object(call, fn_capture_resolver());
    };

    // The second stage has its own inline limits, so it could inline calls that
    // the first stage left because of its limits. It inlines such a call only
    // if needs_second_stage is true for it.
    auto inlines_unreleased = [&](const CallBase& call)
    {
      return (stage == Stage::First) || needs_second_stage(call);
    };

    auto maybe_enqueue_stripped_call = [&](CallBase* call) -> bool
    {
      Function* callee = call->getCalledFunction();

      if((callee == nullptr) || !inlines_unreleased(*call))
      {
        call_states.erase(call);
        return false;
      }

      if(callee->hasFnAttribute(PONY_ATTR_HELD_CHECKED))
      {
        call_states.erase(call);
        return true;
      }

      if(is_unmarked_inline_callee(*call, *callee, *F))
      {
        call_states[call] = {CallKind::UnmarkedInline};
        return true;
      }

      call_states.erase(call);
      return false;
    };

    struct AnalyzeResult
    {
      TargetReachResolution resolution;
      bool visited_root;
    };

    auto analyze_target_reach = [&](CallBase* call, bool allow_inline,
      Stage analyzed_stage) -> AnalyzeResult
    {
      TargetReachAnalyzer analyzer(*call, resolve_body, fn_capture_resolver(),
        get_inlineable_callee_insts, inlines, inlined_insts,
        MAX_INLINES_PER_FN, MAX_INLINED_INSTS_PER_FN, allow_inline,
        analyzed_stage);
      TargetReachResolution res = analyzer.run();
      return {res, analyzer.visited_root()};
    };

    auto strip_and_enqueue = [&](CallBase* call) -> bool
    {
      clear_target_reach_noinline(*call);
      copy_lookup->clear_exposed_cache();
      fn_changed = true;
      any_changed = true;
      return maybe_enqueue_stripped_call(call);
    };

    // Whether the first stage can go past this call, while it is held, when it
    // analyzes a caller of F (TargetReachAnalyzer::goes_past_root).
    auto callers_go_past = [&](const CallBase& call)
    {
      TargetReachAnalyzer analyzer(call, resolve_body, capture_resolver,
        get_inlineable_callee_insts, /*cur_inlines=*/0,
        /*cur_inlined_insts=*/0, MAX_INLINES_PER_FN, MAX_INLINED_INSTS_PER_FN,
        /*allow_inline_release=*/true, Stage::First);
      return analyzer.goes_past_root();
    };

    auto classify_or_strip_target_reach_call = [&](CallBase* call) -> bool
    {
      // If the second stage released or stripped such a call, the analysis of a
      // caller of F could stop at F or run out of steps. So it changes the call
      // only if NoAllocCheck would probably reject F otherwise.
      if((stage == Stage::Second) && !needs_second_stage(*call) &&
        callers_go_past(*call))
      {
        call_states[call] = {CallKind::Skipped};
        return false;
      }

      ArgOriginInfo origin_info = classify_call_arg_origin(*call);

      if(origin_info.origin == ArgPointerOrigin::FromLocalHeapAlloc)
      {
        call_states[call] = {CallKind::AllocReleased};
        return true;
      }

      bool allow_inline = (origin_info.origin == ArgPointerOrigin::FromArg);
      AnalyzeResult result = analyze_target_reach(call, allow_inline,
        Stage::First);

      if(allow_inline &&
        (result.resolution == TargetReachResolution::ReleaseAndInline))
      {
        call_states[call] = {CallKind::ArgReleased, inlines, inlined_insts};
        return true;
      }

      if(result.resolution == TargetReachResolution::StripOnly)
        return strip_and_enqueue(call);

      if(allow_inline && (stage == Stage::Second))
      {
        AnalyzeResult with_constants = analyze_target_reach(call, allow_inline,
          Stage::Second);

        if(with_constants.resolution == TargetReachResolution::ReleaseAndInline)
        {
          call_states[call] = {CallKind::ConstReleased, inlines, inlined_insts};
          return true;
        }

        result.visited_root |= with_constants.visited_root;
      }

      if(!result.visited_root && origin_info.invariant)
        call_states[call] = {CallKind::Skipped};
      else
        call_states.erase(call);

      return false;
    };

    auto scan_and_release_target_reach_calls = [&]() -> bool
    {
      bool has_candidate = any_of(call_states, [&](const auto& entry) {
        return (entry.second.kind == CallKind::UnmarkedInline) ||
          is_released(entry.second.kind);
      });

      for(Instruction& inst : instructions(*F))
      {
        auto* call = dyn_cast<CallBase>(&inst);

        if(call == nullptr)
          continue;

        auto state_it = call_states.find(call);

        if((state_it != call_states.end()) &&
          ((state_it->second.kind == CallKind::Failed) ||
            (state_it->second.kind == CallKind::Skipped)))
          continue;

        if(has_target_reach_noinline(*call))
        {
          if(is_stale_target_reach_noinline(*call))
          {
            has_candidate |= strip_and_enqueue(call);
            continue;
          }

          if((call->getCalledFunction() == nullptr) ||
            (state_it != call_states.end()))
            continue;

          has_candidate |= classify_or_strip_target_reach_call(call);
        }
        else if(!has_candidate && !has_callsite_noinline(*call))
        {
          if(Function* callee = call->getCalledFunction())
          {
            if(callee->hasFnAttribute(PONY_ATTR_HELD_CHECKED) &&
              inlines_unreleased(*call))
              has_candidate = true;
          }
        }
      }

      return has_candidate;
    };

    auto forget_skipped_calls = [&]()
    {
      SmallVector<CallBase*, 4> skipped;

      for(const auto& entry : call_states)
      {
        if(entry.second.kind == CallKind::Skipped)
          skipped.push_back(entry.first);
      }

      for(CallBase* call : skipped)
        call_states.erase(call);
    };

    auto mark_second_stage_call = [](CallBase& call)
    {
      call.addFnAttr(Attribute::get(call.getContext(),
        PONY_ATTR_SECOND_STAGE_CALL));
    };

    auto scan_for_constants = [&]() -> bool
    {
      const DataLayout& DL = F->getParent()->getDataLayout();
      bool has_candidate = false;

      if(devirtualize_constant_indirect_calls(*F, EvalMode::Choices,
        needs_second_stage))
      {
        copy_lookup->clear_exposed_cache();
        fn_devirtualized = true;
        any_changed = true;
      }

      for(Instruction& inst : instructions(*F))
      {
        auto* call = dyn_cast<CallBase>(&inst);
        Function* callee = (call != nullptr) ? call->getCalledFunction() :
          nullptr;

        if((callee == nullptr) || has_target_reach_noinline(*call) ||
          call_states.contains(call) || has_callsite_noinline(*call) ||
          !is_unmarked_inline_callee(*call, *callee, *F) ||
          !get_inlineable_callee_insts(callee) || !needs_second_stage(*call))
          continue;

        SmallVector<Constant*, 8> callee_consts;
        eval_call_arg_consts(*call, *callee, {}, DL, EvalMode::Choices,
          callee_consts);

        if(inlines_for_constants(*call, *callee, *F, callee_consts, DL))
        {
          call_states[call] = {CallKind::UnmarkedInline};
          has_candidate = true;
        }
      }

      has_candidate |= scan_and_release_target_reach_calls();
      return has_candidate;
    };

    auto scan_calls = [&]() -> bool
    {
      return (stage == Stage::First) ? scan_and_release_target_reach_calls() :
        scan_for_constants();
    };

    struct InlineCandidate
    {
      CallBase* call = nullptr;
      Function* callee = nullptr;
      unsigned insts = 0;
    };

    if(scan_calls())
    {
      while((inlines < MAX_INLINES_PER_FN) &&
        (inlined_insts < MAX_INLINED_INSTS_PER_FN))
      {
        InlineCandidate target;
        InlineCandidate arg_cand;
        InlineCandidate unmarked_cand;
        InlineCandidate const_released_cand;
        bool requeued = false;

        for(Instruction& inst : instructions(*F))
        {
          auto* call = dyn_cast<CallBase>(&inst);

          if(call == nullptr)
            continue;

          auto state_it = call_states.find(call);
          bool has_state = (state_it != call_states.end());

          if(has_state && (state_it->second.kind == CallKind::Failed))
            continue;

          Function* callee = call->getCalledFunction();

          if((callee == nullptr) || (callee == F) || callee->isDeclaration() ||
            callee->hasFnAttribute(PONY_ATTR_NEEDS_FFI) ||
            (call->getFunctionType() != callee->getFunctionType()))
            continue;

          bool is_held = !has_callsite_noinline(*call) &&
            callee->hasFnAttribute(PONY_ATTR_HELD_CHECKED) &&
            inlines_unreleased(*call);
          bool is_arg_released = !is_held && has_state &&
            (state_it->second.kind == CallKind::ArgReleased);
          bool is_unmarked_inline = !is_held && has_state &&
            (state_it->second.kind == CallKind::UnmarkedInline);
          bool is_const_released = !is_held && has_state &&
            (state_it->second.kind == CallKind::ConstReleased);
          bool is_pending = !is_held && has_state &&
            (is_unmarked_inline || is_released(state_it->second.kind));

          if(!is_held && !is_pending)
            continue;

          if(!is_held && !is_inlineable_target_reach_callee(*call, callee, F))
            continue;

          if(is_unmarked_inline && (unmarked_cand.call != nullptr))
            continue;

          if(is_const_released && (const_released_cand.call != nullptr))
            continue;

          bool arg_stale = is_arg_released &&
            ((state_it->second.inlines != inlines) ||
              (state_it->second.insts != inlined_insts));

          if(is_arg_released && !arg_stale && (arg_cand.call != nullptr))
            continue;

          if(has_inline_history_cycle(*call, callee))
          {
            call_states[call] = {CallKind::Failed};
            continue;
          }

          if(arg_stale)
          {
            bool still_candidate = classify_or_strip_target_reach_call(call);
            auto updated_it = call_states.find(call);

            if((updated_it == call_states.end()) ||
              (updated_it->second.kind != CallKind::ArgReleased))
            {
              requeued |= still_candidate;
              continue;
            }

            if(arg_cand.call != nullptr)
              continue;
          }

          std::optional<unsigned> insts = get_inlineable_callee_insts(callee);

          if(!insts || (inlined_insts + *insts > MAX_INLINED_INSTS_PER_FN))
          {
            call_states[call] = {CallKind::Failed};
            continue;
          }

          if(is_unmarked_inline)
          {
            unmarked_cand = {call, callee, *insts};
            continue;
          }

          if(is_const_released)
          {
            const_released_cand = {call, callee, *insts};
            continue;
          }

          if(is_arg_released)
          {
            arg_cand = {call, callee, *insts};
            continue;
          }

          target = {call, callee, *insts};
          break;
        }

        if(target.call == nullptr)
        {
          if(requeued)
            continue;

          target = (arg_cand.call != nullptr) ? arg_cand : unmarked_cand;

          // The analysis of this call assumed that all of the remaining inline
          // limits were available. So inline every other ready call first, and
          // repeat the analysis if that used some of them.
          if((target.call == nullptr) && (const_released_cand.call != nullptr))
          {
            target = const_released_cand;
            const CallState& state = call_states.find(target.call)->second;

            if((state.inlines != inlines) || (state.insts != inlined_insts))
            {
              classify_or_strip_target_reach_call(target.call);
              continue;
            }
          }

          if(target.call == nullptr)
            break;
        }

        CallBase* target_call = target.call;
        Function* target_callee = target.callee;
        unsigned target_insts = target.insts;

        bool was_released = false;
        bool from_second_stage =
          target_call->hasFnAttr(PONY_ATTR_SECOND_STAGE_CALL);
        auto target_it = call_states.find(target_call);

        if(target_it != call_states.end())
        {
          was_released = is_released(target_it->second.kind);
          call_states.erase(target_it);
        }

        if(was_released)
          clear_target_reach_noinline(*target_call);

        // Code from other calls needs no marker. In the second stage, such a
        // call can keep a new object of F on the heap, and only inlining the
        // call can change that.
        bool adds_released_code = from_second_stage ||
          ((stage == Stage::Second) && was_released);

        if((stage == Stage::Second) && replace_constant_args(*target_call))
        {
          fn_changed = true;
          any_changed = true;
        }

        AttributeSet old_fn_attrs = F->getAttributes().getFnAttrs();
        InlineFunctionInfo ifi{};

        if(InlineFunction(*target_call, ifi, /*MergeAttributes=*/true,
          /*CalleeAAR=*/nullptr, /*InsertLifetime=*/true,
          /*TrackInlineHistory=*/true).isSuccess())
        {
          inlines++;
          inlined_insts += target_insts;
          inlined_callees.push_back(target_callee);

          if(F->getAttributes().getFnAttrs() != old_fn_attrs)
          {
            callee_inst_cache.clear();
            forget_skipped_calls();
          }

          devirtualize_constant_indirect_calls(*F, EvalMode::Values);
          copy_lookup->clear_exposed_cache();

          if(adds_released_code)
          {
            unsigned insts = second_stage_insts(*F).value_or(0) + target_insts;
            F->setMetadata(PONY_MD_SECOND_STAGE, MDNode::get(F->getContext(),
              ConstantAsMetadata::get(ConstantInt::get(
                Type::getInt32Ty(F->getContext()), insts))));

            for(CallBase* call : ifi.InlinedCallSites)
              mark_second_stage_call(*call);
          }

          fn_inlined = true;
          any_changed = true;

          // The inlined code can turn an argument of a skipped call into a
          // constant.
          if(stage == Stage::Second)
            forget_skipped_calls();

          scan_calls();
        }
        else
        {
          if(was_released)
            set_target_reach_noinline(*target_call);

          call_states[target_call] = {CallKind::Failed};
        }
      }
    }

    if(fn_inlined || fn_devirtualized)
    {
      FAM.invalidate(*F, PreservedAnalyses::none());
      LazyCallGraph::SCC* old_c = FC;
      FC = &updateCGAndAnalysisManagerForCGSCCPass(CG, *FC, *FN, AM, UR, FAM);

      if((FC != old_c || UR.CWorklist.count(old_c)) &&
        any_of(inlined_callees, [&](Function* callee) {
          LazyCallGraph::Node* cn = CG.lookup(*callee);
          return (cn != nullptr) && (CG.lookupSCC(*cn) == old_c);
        }))
        UR.InlinedInternalEdges.insert({FN, old_c});

      if(UR.InvalidatedSCCs.count(FC) || (FC != &C))
        break;
    }
    else if(fn_changed)
    {
      FAM.invalidate(*F, PreservedAnalyses::none());
    }
  }

  if(!any_changed)
    return PreservedAnalyses::all();

  PreservedAnalyses PA;
  PA.preserve<FunctionAnalysisManagerCGSCCProxy>();
  PA.preserveSet<AllAnalysesOn<Function>>();

  // HeapToStack ran before the second stage changed the function.
  if((stage == Stage::Second) && !UR.InvalidatedSCCs.count(FC))
  {
    AM.invalidate(*FC, PA);
    CGSCCPassManager passes;
    addHeapToStackPasses(passes);
    PA.intersect(passes.run(*FC, AM, CG, UR));
  }

  return PA;
}

static bool is_address_taken_outside_noalloc_tables(const Function& F)
{
  SmallVector<const Value*, 8> work = {&F};
  SmallPtrSet<const Value*, 8> visited = {&F};

  while(!work.empty())
  {
    const Value* val = work.pop_back_val();

    for(const Use& use : val->uses())
    {
      const User* user = use.getUser();

      if(val == &F)
      {
        if(const auto* call = dyn_cast<CallBase>(user))
        {
          if(call->isCallee(&use))
            continue;
        }
      }

      if(const auto* gv = dyn_cast<GlobalVariable>(user))
      {
        StringRef name = gv->getName();

        if((name == "llvm.compiler.used") || (name == "llvm.used") ||
          (gv->getMetadata(PONY_MD_NOALLOC_METHODS) != nullptr) ||
          (gv->getMetadata(PONY_MD_VIRTUAL_TARGETS) != nullptr))
          continue;

        return true;
      }

      if(isa<Constant>(user))
      {
        if(visited.insert(user).second)
          work.push_back(user);
        continue;
      }

      return true;
    }
  }

  return false;
}

struct HeapAllocCache
{
  DenseMap<const Function*, bool> cache;

  bool operator()(const Function* F)
  {
    auto it = cache.find(F);

    if(it != cache.end())
      return it->second;

    bool result = function_has_heap_alloc(*F);
    cache[F] = result;
    return result;
  }
};

static bool collect_compiler_used(const Module& M,
  SmallPtrSetImpl<const Function*>& used_fns)
{
  return for_each_compiler_used_function(M, [&](const Function& F) {
    used_fns.insert(&F);
  });
}

// Extracts the linked target Function* from a single-operand metadata node,
// setting `allowed` to false for IPSCCP specialized clones outside
// llvm.compiler.used.
static Function* linked_target_from_metadata(const Function& F,
  const MDNode* node, bool has_compiler_used,
  const SmallPtrSetImpl<const Function*>& compiler_used, bool& allowed)
{
  allowed = !has_compiler_used || compiler_used.contains(&F);

  if(!allowed)
    return nullptr;

  return linked_target_from_md_node(node);
}

static bool is_redirectable_copy_call(const CallBase& call, Function* callee,
  uint8_t cur_alloc, const DenseMap<Function*, Function*>& checked_copies)
{
  if((callee == nullptr) || has_target_reach_noinline(call))
    return false;

  if(!checked_copies.contains(callee))
    return false;

  return !callee->hasFnAttribute(PONY_ATTR_NOALLOC) || (cur_alloc != 0);
}

static bool can_step_for_checked_redirect(const CallBase& call,
  const Function* callee, uint8_t cur_alloc)
{
  if((callee == nullptr) || has_target_reach_noinline(call) ||
    callee->isDeclaration() ||
    !callee->hasFnAttribute(PONY_ATTR_GENERATED) ||
    callee->hasFnAttribute(PONY_ATTR_NEEDS_FFI))
    return false;

  if(callee->hasFnAttribute(PONY_ATTR_NOALLOC))
    return (cur_alloc != 0) && !callee->isDeclarationForLinker();

  return true;
}

static DenseSet<std::pair<Function*, uint8_t>>
find_states_reaching_redirectable_copies(ArrayRef<Function*> roots,
  const DenseMap<Function*, Function*>& checked_copies,
  HeapAllocCache& has_heap_alloc,
  const SmallSetVector<Function*, 32>* skip_clean_roots, bool stop_on_hit)
{
  using State = std::pair<Function*, uint8_t>;
  SmallVector<State, 32> work;
  DenseSet<State> visited;
  DenseMap<State, SmallVector<State, 4>> rev_edges;
  SmallVector<State, 32> reaching_work;
  DenseSet<State> reaching;

  for(Function* root : roots)
  {
    State s{root, static_cast<uint8_t>(has_heap_alloc(root))};

    if(visited.insert(s).second)
      work.push_back(s);
  }

  while(!work.empty())
  {
    auto [F, has_alloc] = work.pop_back_val();
    uint8_t cur_alloc = has_alloc || has_heap_alloc(F);

    for(Instruction& inst : instructions(*F))
    {
      auto* call = dyn_cast<CallBase>(&inst);

      if((call == nullptr) || has_target_reach_noinline(*call))
        continue;

      Function* callee = called_function(*call);

      if(is_redirectable_copy_call(*call, callee, cur_alloc, checked_copies))
      {
        State cur{F, has_alloc};

        if(reaching.insert(cur).second)
          reaching_work.push_back(cur);

        if(stop_on_hit)
          break;

        continue;
      }

      if((callee != nullptr) && checked_copies.contains(callee))
        continue;

      if(!can_step_for_checked_redirect(*call, callee, cur_alloc))
        continue;

      if((skip_clean_roots != nullptr) &&
        skip_clean_roots->contains(callee) && (cur_alloc == 0))
        continue;

      State next{callee, cur_alloc};
      rev_edges[next].push_back({F, has_alloc});

      if(visited.insert(next).second)
        work.push_back(next);
    }
  }

  while(!reaching_work.empty())
  {
    State dst = reaching_work.pop_back_val();
    auto it = rev_edges.find(dst);

    if(it == rev_edges.end())
      continue;

    for(const State& src : it->second)
    {
      if(reaching.insert(src).second)
        reaching_work.push_back(src);
    }
  }

  return reaching;
}

// Clones helpers shared with unchecked callers before redirecting checked
// calls.
static void ensure_private_checked_graph(
  const SmallSetVector<Function*, 32>& checked_roots,
  const SmallPtrSetImpl<Function*>& unchecked_reachable,
  const DenseMap<Function*, Function*>& checked_copies,
  HeapAllocCache& has_heap_alloc)
{
  DenseSet<std::pair<Function*, uint8_t>> needs_private =
    find_states_reaching_redirectable_copies(checked_roots.getArrayRef(),
      checked_copies, has_heap_alloc, &checked_roots, /*stop_on_hit=*/false);

  SmallSetVector<Function*, 16> to_clone;
  SmallSetVector<Function*, 32> callers_to_rewrite;

  for(Function* root : checked_roots)
  {
    if(needs_private.contains({root, 0}) || needs_private.contains({root, 1}))
      callers_to_rewrite.insert(root);
  }

  // Discover functions to clone and rewrite in deterministic call-graph order.
  SmallVector<Function*, 32> order_work(callers_to_rewrite.begin(),
    callers_to_rewrite.end());
  SmallPtrSet<Function*, 32> order_seen(callers_to_rewrite.begin(),
    callers_to_rewrite.end());

  while(!order_work.empty())
  {
    Function* F = order_work.pop_back_val();

    for(Instruction& inst : instructions(*F))
    {
      auto* call = dyn_cast<CallBase>(&inst);

      if((call == nullptr) || has_target_reach_noinline(*call))
        continue;

      Function* callee = called_function(*call);

      if((callee == nullptr) || checked_copies.contains(callee))
        continue;

      if(!needs_private.contains({callee, 0}) &&
        !needs_private.contains({callee, 1}))
        continue;

      if(!checked_roots.contains(callee) &&
        unchecked_reachable.contains(callee))
        to_clone.insert(callee);
      else
        callers_to_rewrite.insert(callee);

      if(order_seen.insert(callee).second)
        order_work.push_back(callee);
    }
  }

  if(to_clone.empty())
    return;

  DenseMap<Function*, Function*> private_copies;

  for(Function* orig : to_clone)
  {
    Function* copy = clone_local(orig, ".noalloc_priv");
    copy->setMetadata(PONY_MD_NOALLOC_CHECKED_COPY, nullptr);
    private_copies[orig] = copy;
    callers_to_rewrite.insert(copy);
  }

  for(Function* fn : callers_to_rewrite)
  {
    for(Instruction& inst : instructions(*fn))
    {
      auto* call = dyn_cast<CallBase>(&inst);

      if((call == nullptr) || has_target_reach_noinline(*call))
        continue;

      Function* callee = called_function(*call);

      if(callee == nullptr)
        continue;

      if(Function* copy = private_copies.lookup(callee))
        call->setCalledOperand(copy);
    }
  }
}

static bool has_resolve_work(Module& M)
{
  bool has_local_noalloc = false;

  for(Function& F : M)
  {
    if(F.hasMetadata(PONY_MD_NOALLOC_CHECKED_COPY) ||
      F.hasMetadata(PONY_MD_NOALLOC_VERSION) ||
      F.hasMetadata(PONY_MD_NOALLOC_UNCHECKED) ||
      F.hasFnAttribute(PONY_ATTR_HELD_CHECKED) ||
      F.hasFnAttribute(PONY_ATTR_CHECKED_ONLY))
      return true;

    if(!has_local_noalloc && is_local_noalloc(F))
      has_local_noalloc = true;
  }

  if((M.getNamedMetadata(PONY_MD_CALL_TARGETS) == nullptr) &&
    !has_local_noalloc)
    return false;

  for(Function& F : M)
  {
    if(F.isDeclaration())
      continue;

    for(Instruction& inst : instructions(F))
    {
      if(auto* call = dyn_cast<CallBase>(&inst))
      {
        if(has_target_reach_noinline(*call))
          return true;
      }
    }
  }

  return false;
}

// Whether redirect_checked_calls could rewrite `root` or a helper it reaches.
static bool copy_reaches_checked_copy(Function* root,
  const DenseMap<Function*, Function*>& checked_copies,
  DenseMap<const Function*, bool>& memo)
{
  auto root_it = memo.find(root);

  if(root_it != memo.end())
    return root_it->second;

  SmallVector<Function*, 16> work = {root};
  SmallPtrSet<Function*, 16> seen = {root};

  while(!work.empty())
  {
    Function* F = work.pop_back_val();
    auto it = memo.find(F);

    if(it != memo.end())
    {
      if(it->second)
      {
        memo[root] = true;
        return true;
      }

      continue;
    }

    for(Instruction& inst : instructions(*F))
    {
      auto* call = dyn_cast<CallBase>(&inst);

      if((call == nullptr) || has_target_reach_noinline(*call))
        continue;

      Function* callee = called_function(*call);

      if(callee == nullptr)
        continue;

      if(checked_copies.contains(callee))
      {
        memo[root] = true;
        return true;
      }

      if(!callee->isDeclaration() &&
        callee->hasFnAttribute(PONY_ATTR_GENERATED) &&
        !callee->hasFnAttribute(PONY_ATTR_NEEDS_FFI) &&
        seen.insert(callee).second)
        work.push_back(callee);
    }
  }

  for(Function* fn : seen)
    memo[fn] = false;

  return false;
}

template <typename Fn>
static void for_each_inspectable_noalloc_copy(Module& M,
  bool has_compiler_used, Fn&& fn)
{
  unsigned checked_copy_md = M.getMDKindID(PONY_MD_NOALLOC_CHECKED_COPY);

  auto visit = [&](const Function& F_const) {
    auto& F = const_cast<Function&>(F_const);

    if(!F.hasExactDefinition())
      return;

    Function* orig = checked_copy_target(F, checked_copy_md);

    if((orig == nullptr) || !is_inspectable_imported_noalloc_target(*orig))
      return;

    fn(F, *orig);
  };

  if(has_compiler_used)
  {
    for_each_compiler_used_function(M, visit);
    return;
  }

  for(Function& F : M)
    visit(F);
}

// Protects inspectable imported \noalloc\ checked copies and local helpers
// they reach from in-place rewriting during redirect_checked_calls (earlier
// KeepNoAllocCalls/InlineHeldCheckedTargets rewrites are covered by the
// soundness invariant on is_inspectable_imported_noalloc_target). When a
// redirectable copy also has a potentially unredirected caller, snapshots it
// into `unmutated_inspect_copies` so checked callers still redirect onto the
// original copy.
static void protect_inspectable_copies(Module& M, bool has_compiler_used,
  const SmallSetVector<Function*, 32>& checked_roots,
  const DenseMap<Function*, Function*>& checked_copies,
  HeapAllocCache& has_heap_alloc,
  SmallVectorImpl<Function*>& extra_unchecked_seeds,
  DenseMap<Function*, Function*>& unmutated_inspect_copies)
{
  SmallVector<std::pair<Function*, Function*>, 8> clean_candidates;

  for_each_inspectable_noalloc_copy(M, has_compiler_used,
    [&](Function& F, Function& orig) {
      auto it = checked_copies.find(&orig);

      if((it != checked_copies.end()) && (it->second != &F))
        return;

      bool is_clean = (it != checked_copies.end());
      bool has_any_direct = false;
      bool has_unredirected_caller = false;

      for(User* user : orig.users())
      {
        auto* cb = dyn_cast<CallBase>(user);

        if((cb == nullptr) || (called_function(*cb) != &orig) ||
          (cb->getFunction() == &orig))
          continue;

        has_any_direct = true;

        if(!is_clean)
          break;

        Function* caller = cb->getFunction();

        if(!checked_roots.contains(caller) || has_target_reach_noinline(*cb) ||
          !has_heap_alloc(caller))
        {
          has_unredirected_caller = true;
          break;
        }
      }

      if(!has_any_direct)
        return;

      if(!is_clean)
      {
        extra_unchecked_seeds.push_back(&F);
        return;
      }

      if(has_unredirected_caller)
        clean_candidates.push_back({&orig, &F});
    });

  DenseMap<const Function*, bool> reaches_memo;

  for(const auto& entry : clean_candidates)
  {
    Function* orig = entry.first;
    Function* F = entry.second;

    if(!copy_reaches_checked_copy(F, checked_copies, reaches_memo))
      continue;

    Function* snap = clone_local(F, ".noalloc_inspect");
    snap->setMetadata(PONY_MD_NOALLOC_CHECKED_COPY, nullptr);
    remap_self_calls(*snap, *F);
    unmutated_inspect_copies[orig] = snap;
    extra_unchecked_seeds.push_back(snap);
  }
}

static void collect_inspectable_noalloc_copies(Module& M,
  bool has_compiler_used,
  const DenseMap<Function*, Function*>& unmutated_inspect_copies,
  DenseMap<Function*, Function*>& inspectable_noalloc_copies)
{
  for_each_inspectable_noalloc_copy(M, has_compiler_used,
    [&](Function& F, Function& orig) {
      bool has_any_direct = any_of(orig.users(), [&](const User* user) {
        const auto* cb = dyn_cast<CallBase>(user);
        return (cb != nullptr) && (called_function(*cb) == &orig) &&
          (cb->getFunction() != &orig);
      });

      if(!has_any_direct)
        return;

      Function* body = unmutated_inspect_copies.lookup(&orig);
      inspectable_noalloc_copies.try_emplace(&orig,
        (body != nullptr) ? body : &F);
    });
}

static bool any_allocating_reaches_copies(
  const DenseMap<Function*, Function*>& inspectable_noalloc_copies,
  HeapAllocCache& has_heap_alloc)
{
  SmallPtrSet<Function*, 32> seen;
  SmallVector<Function*, 32> work;

  for(const auto& entry : inspectable_noalloc_copies)
  {
    if(seen.insert(entry.first).second)
      work.push_back(entry.first);
  }

  while(!work.empty())
  {
    Function* target = work.pop_back_val();

    for(User* user : target->users())
    {
      auto* cb = dyn_cast<CallBase>(user);

      if((cb == nullptr) || (called_function(*cb) != target))
        continue;

      Function* caller = cb->getFunction();

      if(!seen.insert(caller).second)
        continue;

      if(!caller->isDeclarationForLinker() &&
        caller->hasFnAttribute(PONY_ATTR_GENERATED) &&
        has_heap_alloc(caller))
        return true;

      work.push_back(caller);
    }
  }

  return false;
}

static void collect_checked_copies(Module& M, bool has_compiler_used,
  const SmallPtrSetImpl<const Function*>& compiler_used,
  DenseMap<Function*, Function*>& checked_copies,
  SmallPtrSetImpl<Function*>& versioned_origs,
  bool& created_local_fallback)
{
  unsigned checked_copy_md = M.getMDKindID(PONY_MD_NOALLOC_CHECKED_COPY);
  unsigned version_md = M.getMDKindID(PONY_MD_NOALLOC_VERSION);

  auto register_copy = [&](Function& copy, unsigned md_kind,
    bool is_version)
  {
    if(has_compiler_used && !compiler_used.contains(&copy))
      return;

    if(Function* orig = checked_copy_target(copy, md_kind))
    {
      checked_copies.try_emplace(orig, &copy);

      if(is_version)
        versioned_origs.insert(orig);
    }
  };

  for(Function& F : M)
  {
    register_copy(F, checked_copy_md, false);
    register_copy(F, version_md, true);
  }

  // Create lazy non-NoIPA fallback copies for local held targets that still
  // have uninlined direct callers so HeapToStack can inspect them.
  SmallVector<Function*, 4> local_held_with_callers;

  for(Function& F : M)
  {
    if(F.isDeclarationForLinker() ||
      !F.hasFnAttribute(PONY_ATTR_HELD_CHECKED) ||
      checked_copies.contains(&F))
      continue;

    bool has_caller = any_of(F.users(), [&](const User* user) {
      const auto* cb = dyn_cast<CallBase>(user);
      return (cb != nullptr) && (called_function(*cb) == &F) &&
        (cb->getFunction() != &F) &&
        !has_target_reach_noinline(*cb) &&
        !cb->getFunction()->hasMetadata(PONY_MD_NOALLOC_UNCHECKED);
    });

    if(has_caller)
      local_held_with_callers.push_back(&F);
  }

  for(Function* F : local_held_with_callers)
  {
    Function* copy = clone_local(F, ".noalloc_checked_copy");
    remap_self_calls(*copy, *F);
    release_held_checked(*copy, /*keep_noipa=*/false);
    checked_copies[F] = copy;
    created_local_fallback = true;
  }

  // Skip checked copies of \noalloc\ functions that would expose a call
  // NoAllocCheck records or rejects to the caller's check.
  SmallVector<Function*, 8> unused_origs;
  DenseMap<const Function*, bool> rec_memo;

  for(const auto& entry : checked_copies)
  {
    Function* orig = entry.first;
    Function* copy = entry.second;

    if(orig->hasFnAttribute(PONY_ATTR_NOALLOC))
    {
      bool has_any_direct = false;
      SmallVector<CallBase*, 4> tr_calls;

      for(User* user : orig->users())
      {
        auto* cb = dyn_cast<CallBase>(user);

        if((cb == nullptr) || (called_function(*cb) != orig) ||
          (cb->getFunction() == orig))
          continue;

        has_any_direct = true;

        if(has_target_reach_noinline(*cb))
          tr_calls.push_back(cb);
      }

      if(!has_any_direct ||
        (orig->isDeclarationForLinker() &&
          !is_inspectable_imported_noalloc_target(*orig)))
      {
        unused_origs.push_back(orig);
        continue;
      }

      if(copy_exposes_caller_check(*copy, checked_copies, rec_memo,
        /*pre_inlining=*/false))
      {
        unused_origs.push_back(orig);
        continue;
      }

      // Clear PONY_ATTR_TARGET_REACH_NOINLINE so later redirection rewrites
      // these calls.
      for(CallBase* cb : tr_calls)
        clear_target_reach_noinline(*cb);

      continue;
    }

    bool has_direct_caller = any_of(orig->users(), [&](const User* user) {
      const auto* cb = dyn_cast<CallBase>(user);
      return (cb != nullptr) && (called_function(*cb) == orig) &&
        (cb->getFunction() != orig) &&
        !has_target_reach_noinline(*cb);
    });

    if(!has_direct_caller)
      unused_origs.push_back(orig);
  }

  for(Function* orig : unused_origs)
    checked_copies.erase(orig);
}

static SmallPtrSet<Function*, 32> compute_unchecked_reachable(Module& M,
  const SmallSetVector<Function*, 32>& checked_roots,
  ArrayRef<Function*> extra_seeds = {})
{
  SmallPtrSet<Function*, 32> unchecked_reachable;
  SmallVector<Function*, 32> work;

  for(Function* seed : extra_seeds)
  {
    if((seed != nullptr) && !seed->isDeclaration() &&
      !checked_roots.contains(seed) &&
      unchecked_reachable.insert(seed).second)
      work.push_back(seed);
  }

  for(Function& F : M)
  {
    if(F.isDeclaration() || checked_roots.contains(&F) ||
      F.hasMetadata(PONY_MD_NOALLOC_CHECKED_COPY))
      continue;

    if(!F.hasLocalLinkage() || !F.hasFnAttribute(PONY_ATTR_GENERATED) ||
      is_only_virtual_target(&F) ||
      F.hasMetadata(PONY_MD_NOALLOC_UNCHECKED) ||
      (F.hasAddressTaken() && is_address_taken_outside_noalloc_tables(F)))
    {
      if(unchecked_reachable.insert(&F).second)
        work.push_back(&F);
    }
  }

  while(!work.empty())
  {
    Function* F = work.pop_back_val();

    for(Instruction& inst : instructions(*F))
    {
      auto* call = dyn_cast<CallBase>(&inst);

      if(call == nullptr)
        continue;

      if(Function* callee = called_function(*call))
      {
        if(!callee->isDeclaration() && !checked_roots.contains(callee) &&
          unchecked_reachable.insert(callee).second)
          work.push_back(callee);
      }
    }
  }

  return unchecked_reachable;
}

static void version_unversioned_vts(Module& M,
  const SmallVectorImpl<Function*>& unversioned_vts,
  SmallSetVector<Function*, 32>& checked_roots,
  DenseMap<Function*, Function*>& checked_copies,
  HeapAllocCache& has_heap_alloc)
{
  if(unversioned_vts.empty())
    return;

  DenseSet<std::pair<Function*, uint8_t>> needs_version =
    find_states_reaching_redirectable_copies(unversioned_vts, checked_copies,
      has_heap_alloc, /*skip_clean_roots=*/nullptr, /*stop_on_hit=*/true);

  SmallVector<GlobalValue*, 4> lazy_versions;

  for(Function* V : unversioned_vts)
  {
    if(!needs_version.contains({V, static_cast<uint8_t>(has_heap_alloc(V))}))
      continue;

    Function* version = clone_local(V, ".noalloc_version");
    remap_self_calls(*version, *V);
    version->setMetadata(PONY_MD_NOALLOC_VERSION,
      MDNode::get(M.getContext(), ValueAsMetadata::get(V)));
    lazy_versions.push_back(version);
    checked_roots.insert(version);
    checked_copies[V] = version;
  }

  if(!lazy_versions.empty())
    appendToCompilerUsed(M, lazy_versions);
}

// Returns whether it redirected a call.
static bool redirect_checked_calls(
  const SmallSetVector<Function*, 32>& checked_roots,
  const SmallPtrSetImpl<Function*>& unchecked_reachable,
  const DenseMap<Function*, Function*>& checked_copies,
  HeapAllocCache& has_heap_alloc)
{
  if(checked_roots.empty())
    return false;

  SmallSetVector<Function*, 32> checked_scope;
  const unsigned max_hops = checked_copies.size() + 2;
  bool changed = false;

  for(unsigned hop = 0; hop < max_hops; hop++)
  {
    ensure_private_checked_graph(checked_roots, unchecked_reachable,
      checked_copies, has_heap_alloc);

    checked_scope.clear();
    SmallVector<Function*, 32> scope_work;

    for(Function* root : checked_roots)
    {
      if(checked_scope.insert(root))
        scope_work.push_back(root);
    }

    while(!scope_work.empty())
    {
      Function* F = scope_work.pop_back_val();

      for(Instruction& inst : instructions(*F))
      {
        auto* call = dyn_cast<CallBase>(&inst);

        if((call == nullptr) || has_target_reach_noinline(*call))
          continue;

        Function* callee = called_function(*call);

        if((callee != nullptr) && !callee->isDeclaration() &&
          callee->hasFnAttribute(PONY_ATTR_GENERATED) &&
          !callee->hasFnAttribute(PONY_ATTR_NEEDS_FFI) &&
          !checked_copies.contains(callee) &&
          !unchecked_reachable.contains(callee) &&
          checked_scope.insert(callee))
          scope_work.push_back(callee);
      }
    }

    SmallPtrSet<Function*, 32> alloc_reachable;
    SmallVector<Function*, 32> alloc_work;

    for(Function* F : checked_scope)
    {
      if(has_heap_alloc(F) && alloc_reachable.insert(F).second)
        alloc_work.push_back(F);
    }

    while(!alloc_work.empty())
    {
      Function* F = alloc_work.pop_back_val();

      for(Instruction& inst : instructions(*F))
      {
        auto* call = dyn_cast<CallBase>(&inst);

        if((call == nullptr) || has_target_reach_noinline(*call))
          continue;

        Function* callee = called_function(*call);

        if((callee != nullptr) && checked_scope.contains(callee) &&
          alloc_reachable.insert(callee).second)
          alloc_work.push_back(callee);
      }
    }

    bool hop_redirected = false;

    for(Function* F : checked_scope)
    {
      uint8_t cur_alloc = static_cast<uint8_t>(alloc_reachable.contains(F));

      for(Instruction& inst : instructions(*F))
      {
        auto* call = dyn_cast<CallBase>(&inst);

        if(call == nullptr)
          continue;

        Function* callee = called_function(*call);

        if(!is_redirectable_copy_call(*call, callee, cur_alloc, checked_copies))
          continue;

        Function* copy = checked_copies.lookup(callee);

        if(copy == nullptr)
          continue;

        call->setCalledOperand(copy);
        hop_redirected = true;
      }
    }

    if(!hop_redirected)
      break;

    changed = true;
  }

  return changed;
}

// Runs HeapToStack again on each function that ponyc generated, callees before
// callers, because a caller's object can move only if the callee doesn't keep
// it. Inspects `inspectable_noalloc_copies` in place of their imported symbols
// without redirecting calls, visiting callees reached through those copies
// before callers. When `affected_seeds` is non-null, only promotes functions
// in SCCs that transitively reach a seed. Returns whether it changed
// something.
static bool promote_objects(Module& M, ModuleAnalysisManager& MAM,
  const DenseMap<Function*, Function*>& inspectable_noalloc_copies,
  const SmallPtrSetImpl<Function*>* affected_seeds = nullptr)
{
  auto& FAM =
    MAM.getResult<FunctionAnalysisManagerModuleProxy>(M).getManager();
  CallGraph graph(M);

  for(const auto& entry : inspectable_noalloc_copies)
  {
    graph.getOrInsertFunction(entry.first)->addCalledFunction(nullptr,
      graph.getOrInsertFunction(entry.second));
  }

  auto resolve_body = [&](const Function* callee) -> const Function* {
    if((callee == nullptr) || !callee->isDeclarationForLinker())
      return callee;

    if(Function* copy =
      inspectable_noalloc_copies.lookup(const_cast<Function*>(callee)))
      return copy;

    return callee;
  };

  bool has_copies = !inspectable_noalloc_copies.empty();
  auto promote_fn = [&](Function& F) -> bool {
    return has_copies ? runHeapToStackOnFunction(F, FAM, resolve_body) :
      runHeapToStackOnFunction(F, FAM);
  };
  SmallPtrSet<Function*, 32> affected;

  if(affected_seeds != nullptr)
    affected.insert(affected_seeds->begin(), affected_seeds->end());

  bool changed = false;

  for(auto scc = scc_begin(&graph); !scc.isAtEnd(); ++scc)
  {
    if(affected_seeds != nullptr)
    {
      bool scc_affected = false;

      for(const CallGraphNode* node : *scc)
      {
        Function* F = node->getFunction();

        if((F != nullptr) && affected.contains(F))
        {
          scc_affected = true;
          break;
        }

        for(const auto& edge : *node)
        {
          Function* callee = edge.second->getFunction();

          if((callee != nullptr) && affected.contains(callee))
          {
            scc_affected = true;
            break;
          }
        }

        if(scc_affected)
          break;
      }

      if(!scc_affected)
        continue;

      for(const CallGraphNode* node : *scc)
      {
        if(Function* F = node->getFunction())
          affected.insert(F);
      }
    }

    SmallVector<Function*, 4> scc_fns;

    for(const CallGraphNode* node : *scc)
    {
      Function* F = node->getFunction();

      if((F != nullptr) && !F->isDeclarationForLinker() &&
        F->hasFnAttribute(PONY_ATTR_GENERATED) &&
        function_has_heap_alloc(*F))
        scc_fns.push_back(F);
    }

    if(scc_fns.empty())
      continue;

    if(scc_fns.size() == 1)
    {
      changed |= promote_fn(*scc_fns[0]);
      continue;
    }

    size_t idx = 0;
    size_t remaining = scc_fns.size();
    const size_t max_steps = std::max<size_t>(scc_fns.size() * 16, 64);

    for(size_t step = 0;
      (step < max_steps) && (remaining > 0) && !scc_fns.empty(); step++)
    {
      Function* F = scc_fns[idx];

      if(promote_fn(*F))
      {
        changed = true;

        if(!function_has_heap_alloc(*F))
        {
          scc_fns.erase(scc_fns.begin() + idx);
          remaining = scc_fns.size();

          if(idx == scc_fns.size())
            idx = 0;

          continue;
        }

        remaining = scc_fns.size() - 1;
      }
      else
      {
        remaining--;
      }

      idx = (idx + 1) % scc_fns.size();
    }
  }

  return changed;
}

static bool promote_objects(Module& M, ModuleAnalysisManager& MAM)
{
  DenseMap<Function*, Function*> empty_copies;
  return promote_objects(M, MAM, empty_copies);
}

static void cleanup_checked_markers(Module& M, ModuleAnalysisManager& MAM,
  bool has_compiler_used,
  const SmallPtrSetImpl<const Function*>& compiler_used,
  bool has_target_reach, bool run_dce)
{
  // Local targets with PONY_MD_NOALLOC_UNCHECKED snapshots keep NoIPA under
  // PONY_ATTR_HELD_NOIPA until NoAllocCheck settles them.
  SmallPtrSet<Function*, 8> unchecked_targets;
  SmallPtrSet<Function*, 16> copies_to_unuse;

  for(Function& F : M)
  {
    if(MDNode* node = F.getMetadata(PONY_MD_NOALLOC_UNCHECKED))
    {
      bool allowed = false;

      if(Function* target = linked_target_from_metadata(F, node,
        has_compiler_used, compiler_used, allowed))
        unchecked_targets.insert(target);
    }

    if(F.hasMetadata(PONY_MD_NOALLOC_CHECKED_COPY))
    {
      F.setMetadata(PONY_MD_NOALLOC_CHECKED_COPY, nullptr);
      copies_to_unuse.insert(&F);
    }
  }

  if(!copies_to_unuse.empty())
  {
    removeFromUsedLists(M, [&](Constant* value) {
      return copies_to_unuse.contains(dyn_cast<Function>(value));
    });
  }

  for(Function& F : M)
  {
    if(F.hasFnAttribute(PONY_ATTR_HELD_CHECKED))
    {
      release_held_checked(F,
        /*keep_noipa=*/unchecked_targets.contains(&F));
    }

    F.removeFnAttr(PONY_ATTR_CHECKED_ONLY);

    if(has_target_reach && !F.isDeclaration())
    {
      for(Instruction& inst : instructions(F))
      {
        if(auto* call = dyn_cast<CallBase>(&inst))
          call->removeFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE);
      }
    }
  }

  if(!copies_to_unuse.empty() || run_dce)
    GlobalDCEPass().run(M, MAM);
}

PreservedAnalyses ResolveCheckedCalls::run(Module& M,
  ModuleAnalysisManager& MAM)
{
  bool changed = false;
  auto& FAM =
    MAM.getResult<FunctionAnalysisManagerModuleProxy>(M).getManager();

  // HeapToStack can have inlined a marked call into a function without the
  // metadata.
  for(Function& F : M)
  {
    if(F.hasMetadata(PONY_MD_SECOND_STAGE))
    {
      F.setMetadata(PONY_MD_SECOND_STAGE, nullptr);
      changed = true;
    }

    for(Instruction& inst : instructions(F))
    {
      auto* call = dyn_cast<CallBase>(&inst);

      if((call != nullptr) && call->hasFnAttr(PONY_ATTR_SECOND_STAGE_CALL))
      {
        call->removeFnAttr(PONY_ATTR_SECOND_STAGE_CALL);
        changed = true;
      }
    }
  }

  // Full LTO does this before HeapToStack. In ThinLTO, LLVM still inlines there
  // (see FoldTagTests).
  {
    ImportedConstants constants(M);
    changed |= !constants.empty();

    for(Function& F : M)
    {
      if(!F.isDeclaration() && F.hasFnAttribute(PONY_ATTR_GENERATED))
        changed |= !FoldTagTests().run(F, FAM).areAllPreserved();
    }
  }

  // LLVM can also have removed a use of an object after HeapToStack ran. This
  // comes before the redirects, because they depend on which functions
  // allocate.
  changed |= promote_objects(M, MAM);

  if(!has_resolve_work(M))
    return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();

  bool has_target_reach = false;

  for(Function& F : M)
  {
    for(Instruction& inst : instructions(F))
    {
      auto* call = dyn_cast<CallBase>(&inst);

      if((call == nullptr) || !has_target_reach_noinline(*call))
        continue;

      if(!strip_stale_target_reach_noinline(*call))
        has_target_reach = true;
    }
  }

  SmallPtrSet<const Function*, 16> compiler_used;
  bool has_compiler_used = collect_compiler_used(M, compiler_used);

  DenseMap<Function*, Function*> checked_copies;
  SmallPtrSet<Function*, 8> versioned_origs;
  bool created_local_fallback = false;
  collect_checked_copies(M, has_compiler_used, compiler_used, checked_copies,
    versioned_origs, created_local_fallback);

  bool any_redirected = false;
  HeapAllocCache has_heap_alloc;
  DenseMap<Function*, Function*> unmutated_inspect_copies;

  if(!checked_copies.empty())
  {
    SmallSetVector<Function*, 32> checked_roots;
    SmallVector<Function*, 8> unversioned_vts;

    for(Function& F : M)
    {
      if(F.isDeclaration())
        continue;

      if(is_local_noalloc(F) ||
        (F.hasMetadata(PONY_MD_NOALLOC_VERSION) &&
          (!has_compiler_used || compiler_used.contains(&F))) ||
        (!F.isDeclarationForLinker() &&
          F.hasFnAttribute(PONY_ATTR_HELD_CHECKED)))
      {
        checked_roots.insert(&F);
      }
      else if(is_only_virtual_target(&F) && !versioned_origs.contains(&F))
      {
        unversioned_vts.push_back(&F);
      }
    }

    version_unversioned_vts(M, unversioned_vts, checked_roots, checked_copies,
      has_heap_alloc);

    SmallVector<Function*, 8> extra_unchecked_seeds;
    protect_inspectable_copies(M, has_compiler_used, checked_roots,
      checked_copies, has_heap_alloc, extra_unchecked_seeds,
      unmutated_inspect_copies);

    SmallPtrSet<Function*, 32> unchecked_reachable =
      compute_unchecked_reachable(M, checked_roots, extra_unchecked_seeds);
    any_redirected = redirect_checked_calls(checked_roots, unchecked_reachable,
      checked_copies, has_heap_alloc);
  }

  DenseMap<Function*, Function*> inspectable_noalloc_copies;
  collect_inspectable_noalloc_copies(M, has_compiler_used,
    unmutated_inspect_copies, inspectable_noalloc_copies);

  if(any_redirected ||
    (!inspectable_noalloc_copies.empty() &&
      any_allocating_reaches_copies(inspectable_noalloc_copies,
        has_heap_alloc)))
  {
    SmallPtrSet<Function*, 32> affected_seeds;

    for(const auto& entry : inspectable_noalloc_copies)
      affected_seeds.insert(entry.first);

    if(any_redirected)
    {
      for(const auto& entry : checked_copies)
        affected_seeds.insert(entry.second);
    }

    promote_objects(M, MAM, inspectable_noalloc_copies, &affected_seeds);
  }

  cleanup_checked_markers(M, MAM, has_compiler_used, compiler_used,
    has_target_reach,
    any_redirected || created_local_fallback ||
      !unmutated_inspect_copies.empty());
  return PreservedAnalyses::none();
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

// Reverts a local held virtual target back to its unchecked snapshot, moving
// all uses (including direct calls, because Attribute::NoIPA prevented LTO
// from running IPO across the target) onto `unchecked`.
static void revert_target(Function* target, Function* unchecked)
{
  unchecked->setLinkage(target->getLinkage());
  unchecked->setVisibility(target->getVisibility());
  unchecked->setDSOLocal(target->isDSOLocal());
  unchecked->setUnnamedAddr(target->getUnnamedAddr());
  unchecked->setComdat(target->getComdat());
  unchecked->addFnAttr(target->getFnAttribute(PONY_ATTR_VIRTUAL_TARGET));

  target->replaceAllUsesWith(unchecked);

  std::string name = target->getName().str();
  unchecked->takeName(target);
  target->setName(name + ".checked");
  target->setComdat(nullptr);
  target->setLinkage(GlobalValue::InternalLinkage);
  target->removeFnAttr(PONY_ATTR_VIRTUAL_TARGET);
}

// Settles local virtual targets with PONY_MD_NOALLOC_UNCHECKED snapshots to a
// monotonic fixpoint first, then releases their PONY_ATTR_HELD_NOIPA hold and
// settles PONY_MD_NOALLOC_VERSION versions on the resulting IR (a version may
// call a held target that reverted). This relies on ResolveCheckedCalls having
// redirected held-target calls onto PONY_MD_NOALLOC_VERSION copies; any call
// devirtualized later conservatively reverts the held target.
static bool use_noalloc_versions(Module& module, ModuleAnalysisManager& MAM)
{
  SmallPtrSet<const Function*, 16> compiler_used;
  bool has_compiler_used = collect_compiler_used(module, compiler_used);

  MapVector<Function*, Function*> all_unchecked;
  MapVector<Function*, Function*> pending_unchecked;
  SmallPtrSet<Function*, 8> seen_unchecked_targets;

  for(Function& function : module)
  {
    if(MDNode* node = function.getMetadata(PONY_MD_NOALLOC_UNCHECKED))
    {
      function.setMetadata(PONY_MD_NOALLOC_UNCHECKED, nullptr);

      bool allowed = false;
      Function* target = linked_target_from_metadata(function, node,
        has_compiler_used, compiler_used, allowed);

      if(!allowed)
        continue;

      if((target != nullptr) && !seen_unchecked_targets.insert(target).second)
        continue;

      all_unchecked[&function] = target;

      if(is_only_virtual_target(target) &&
        (target->getFunctionType() == function.getFunctionType()))
        pending_unchecked[&function] = target;
    }
  }

  if(!all_unchecked.empty())
  {
    for(bool reverted = true; reverted && !pending_unchecked.empty();)
    {
      reverted = false;
      Checker checker(module, /*into_targets=*/true);
      SmallPtrSet<Function*, 4> reverted_set;
      SmallVector<std::pair<Function*, Function*>, 4> to_revert;

      for(auto [unchecked, target] : pending_unchecked)
      {
        AllocInfo found = {};
        bool keep = (checker.check(*unchecked, found) ||
          checker.has_recorded_calls(*unchecked)) &&
          !checker.check(*target, found) &&
          !checker.has_recorded_calls(*target);

        if(!keep)
        {
          to_revert.push_back({unchecked, target});
          reverted_set.insert(unchecked);
        }
      }

      if(!to_revert.empty())
      {
        reverted = true;

        for(auto [unchecked, target] : to_revert)
          revert_target(target, unchecked);

        pending_unchecked.remove_if(
          [&](const std::pair<Function*, Function*>& p) {
            return reverted_set.contains(p.first);
          });
      }
    }

    for(auto [unchecked, target] : all_unchecked)
    {
      if(target != nullptr)
        release_held_noipa(*target);
    }

    removeFromUsedLists(module, [&](Constant* value) {
      return all_unchecked.contains(dyn_cast<Function>(value));
    });
  }

  MapVector<Function*, Function*> versions;
  SmallPtrSet<Function*, 8> seen_version_targets;

  for(Function& function : module)
  {
    if(MDNode* node = function.getMetadata(PONY_MD_NOALLOC_VERSION))
    {
      function.setMetadata(PONY_MD_NOALLOC_VERSION, nullptr);

      bool allowed = false;
      Function* target = linked_target_from_metadata(function, node,
        has_compiler_used, compiler_used, allowed);

      if(!allowed)
        continue;

      if((target != nullptr) && !seen_version_targets.insert(target).second)
        continue;

      versions[&function] = target;
    }
  }

  if(!versions.empty())
  {
    // Check every version before replacing a function, because the checker
    // caches its results.
    Checker checker(module, /*into_targets=*/true);
    SmallVector<std::pair<Function*, Function*>, 4> replacements;

    for(auto [version, target] : versions)
    {
      AllocInfo found = {};

      // LLVM can change the parameters of an internal function if it knows all
      // calls of it.
      if(is_only_virtual_target(target) &&
        (target->getFunctionType() == version->getFunctionType()) &&
        (checker.check(*target, found) ||
          checker.has_recorded_calls(*target)) &&
        !checker.check(*version, found) &&
        !checker.has_recorded_calls(*version))
        replacements.push_back({target, version});
    }

    removeFromUsedLists(module, [&](Constant* value) {
      return versions.contains(dyn_cast<Function>(value));
    });

    for(auto [target, version] : replacements)
      replace_target(target, version);
  }

  if(all_unchecked.empty() && versions.empty())
    return false;

  // Unused versions or unchecked snapshots must not keep other functions in
  // the program, because NoAllocCheck would record them.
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
