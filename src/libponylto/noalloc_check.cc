#include "noalloc_check.h"
#include "gc_calls.h"
#include "heap_to_stack.h"
#include "noalloc_records.h"
#include "../common/call_targets.h"
#include "../common/lto_attributes.h"
#include "../common/lto_metadata.h"
#include "../common/new_object_checks.h"
#include "../common/runtime_names.h"

#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/MapVector.h>
#include <llvm/ADT/PriorityWorklist.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SetVector.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/StringMap.h>
#include <llvm/ADT/StringSet.h>
#include <llvm/Analysis/InlineCost.h>
#include <llvm/IR/Attributes.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DiagnosticInfo.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/IntrinsicInst.h>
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
// can_allocate in src/common/gc_call_redirect.h keeps a shorter list because
// its rule also counts memory writes, such as the flag.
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
  if(function.isDeclaration() || !function.hasAddressTaken() ||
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
// so a caller that passes a local object does not keep the helper's \noalloc\
// call inlineable for callers that do not.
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
      F.hasFnAttribute(PONY_ATTR_GENERATED) &&
      F.hasFnAttribute(PONY_ATTR_NOALLOC) &&
      !F.hasFnAttribute(PONY_ATTR_NEEDS_FFI) &&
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

static bool wire_direct_noinline_noalloc_copies(
  const SmallVectorImpl<GlobalValue*>& checked_copies,
  const SmallSetVector<Function*, 32>& checked,
  const DenseMap<Function*, Function*>& noalloc_checked_copies)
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

  bool changed = false;

  for(Function* F : callers_to_wire)
  {
    for(Instruction& inst : instructions(*F))
    {
      auto* call = dyn_cast<CallBase>(&inst);

      if((call == nullptr) || call->hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE))
        continue;

      Function* callee = called_function(*call);

      if(callee == nullptr)
        continue;

      Function* copy = noalloc_checked_copies.lookup(callee);

      if((copy != nullptr) && callee->hasFnAttribute(Attribute::NoInline) &&
        (copy != F))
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

  if(!target_reach.noalloc_fns.empty())
  {
    CallTargetMatcher target_matcher(target_reach.noalloc_fns,
      module.getDataLayout());

    for(Function* function : checked)
    {
      for(Instruction& inst : instructions(*function))
      {
        auto* call = dyn_cast<CallBase>(&inst);

        if((call == nullptr) || call->isNoInline())
          continue;

        if(Function* callee = called_function(*call))
        {
          if(callee->hasFnAttribute(Attribute::NoInline))
            continue;
        }

        if(target_matcher.can_run_any(*call) &&
          !flow.may_pass_local_object(*call))
        {
          mark_noinline(*call);
          call->addFnAttr(Attribute::get(call->getContext(),
            PONY_ATTR_TARGET_REACH_NOINLINE));
        }
      }
    }
  }

  changed |= wire_direct_noinline_noalloc_copies(checked_copies, checked,
    noalloc_checked_copies);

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
      } else if(!is_codegen_non_alloc_function(callee->getName())) {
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
      changed |= wire_direct_noinline_noalloc_copies(checked_copies, checked,
        noalloc_checked_copies);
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

static bool arg_derives_from_local_heap_alloc(const Value* root)
{
  SmallVector<const Value*, 32> work = {root};
  SmallPtrSet<const Value*, 32> visited;
  unsigned steps = 0;
  constexpr unsigned MAX_STEPS = 256;

  while(!work.empty() && (steps < MAX_STEPS))
  {
    const Value* value = work.pop_back_val();

    if(!type_contains_pointer(value->getType()) || isa<Constant>(value) ||
      !visited.insert(value).second)
      continue;

    steps++;

    if(RemoveNativeStoreChecksOfNewObjects::is_heap_allocation(value))
      return true;

    if(isa<Argument>(value))
      continue;

    if(const auto* alloca_inst = dyn_cast<AllocaInst>(value))
    {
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

    if(enqueue_transparent_pointer_operands(value, work,
      /*require_pointer_bitcast=*/false))
      continue;

    if(const auto* cb = dyn_cast<CallBase>(value))
    {
      if(const Value* ret_arg = cb->getReturnedArgOperand())
        work.push_back(ret_arg);

      if((cb->getMetadata(PONY_MD_NEWCALL) != nullptr) && (cb->arg_size() > 0))
        work.push_back(cb->getArgOperand(0));
    }
  }

  return false;
}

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

PreservedAnalyses InlineHeldCheckedTargets::run(LazyCallGraph::SCC &C,
  CGSCCAnalysisManager &AM, LazyCallGraph &CG, CGSCCUpdateResult &UR)
{
  SmallVector<Function*, 4> functions;
  bool has_checked = false;

  for(LazyCallGraph::Node &node : C)
  {
    Function& F = node.getFunction();

    if(!F.isDeclaration() && is_checked_only_function(F))
    {
      functions.push_back(&F);
      has_checked = true;
    }
  }

  if(!has_checked)
    return PreservedAnalyses::all();

  auto& FAM =
    AM.getResult<FunctionAnalysisManagerCGSCCProxy>(C, CG).getManager();
  LazyCallGraph::SCC* FC = &C;
  bool any_changed = false;
  constexpr unsigned MAX_INLINES_PER_FN = 64;
  constexpr unsigned MAX_INLINE_CALLEE_INSTS = 2000;
  constexpr unsigned MAX_INLINED_INSTS_PER_FN = 8000;

  for(Function* F : functions)
  {
    LazyCallGraph::Node* FN = CG.lookup(*F);

    if((FN == nullptr) || (CG.lookupSCC(*FN) != FC))
      continue;

    unsigned inlines = 0;
    unsigned inlined_insts = 0;
    bool fn_inlined = false;
    SmallPtrSet<CallBase*, 4> released_calls;
    SmallPtrSet<CallBase*, 4> failed_calls;
    DenseMap<Function*, int> callee_inst_cache;
    SmallVector<Function*, 4> inlined_callees;

    auto release_target_reach_calls = [&]() -> bool
    {
      bool has_candidate = !released_calls.empty();

      for(Instruction& inst : instructions(*F))
      {
        auto* call = dyn_cast<CallBase>(&inst);

        if((call == nullptr) || failed_calls.contains(call))
          continue;

        if(call->hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE))
        {
          if(released_calls.contains(call))
            continue;

          bool has_local_alloc = any_of(call->args(), [](const Use& arg) {
            return type_contains_pointer(arg->getType()) &&
              arg_derives_from_local_heap_alloc(arg.get());
          });

          if(has_local_alloc)
          {
            released_calls.insert(call);
            has_candidate = true;
          }
        }
        else if(!has_candidate)
        {
          if(Function* callee = call->getCalledFunction())
          {
            if(callee->hasFnAttribute(PONY_ATTR_HELD_CHECKED))
              has_candidate = true;
          }
        }
      }

      return has_candidate;
    };

    if(!release_target_reach_calls())
      continue;

    while((inlines < MAX_INLINES_PER_FN) &&
      (inlined_insts < MAX_INLINED_INSTS_PER_FN))
    {
      CallBase* target_call = nullptr;
      Function* target_callee = nullptr;
      unsigned target_insts = 0;

      for(Instruction& inst : instructions(*F))
      {
        auto* call = dyn_cast<CallBase>(&inst);

        if((call == nullptr) || failed_calls.contains(call))
          continue;

        Function* callee = call->getCalledFunction();

        if((callee == nullptr) || (callee == F) || callee->isDeclaration() ||
          callee->hasFnAttribute(PONY_ATTR_NEEDS_FFI) ||
          (call->getFunctionType() != callee->getFunctionType()))
          continue;

        bool eligible = callee->hasFnAttribute(PONY_ATTR_HELD_CHECKED) ||
          (released_calls.contains(call) &&
            callee->hasFnAttribute(PONY_ATTR_GENERATED) &&
            (!callee->hasFnAttribute(Attribute::NoInline) ||
              callee->hasFnAttribute(PONY_ATTR_HELD_INLINE)));

        if(!eligible)
          continue;

        LazyCallGraph::Node* callee_node = CG.lookup(*callee);

        if((callee_node != nullptr) && (CG.lookupSCC(*callee_node) == FC) &&
          UR.InlinedInternalEdges.count({FN, FC}))
        {
          released_calls.erase(call);
          failed_calls.insert(call);
          continue;
        }

        auto cache_it = callee_inst_cache.find(callee);
        int insts = -1;

        if(cache_it != callee_inst_cache.end())
        {
          insts = cache_it->second;
        }
        else
        {
          unsigned n = count_callee_insts(*callee, MAX_INLINE_CALLEE_INSTS);

          if((n <= MAX_INLINE_CALLEE_INSTS) &&
            AttributeFuncs::areInlineCompatible(*F, *callee) &&
            isInlineViable(*callee).isSuccess() &&
            all_defined_refs_are_descendants(*callee, CG, FC->getOuterRefSCC()))
            insts = static_cast<int>(n);

          callee_inst_cache[callee] = insts;
        }

        if((insts < 0) ||
          (inlined_insts + static_cast<unsigned>(insts) >
            MAX_INLINED_INSTS_PER_FN))
        {
          released_calls.erase(call);
          failed_calls.insert(call);
          continue;
        }

        target_call = call;
        target_callee = callee;
        target_insts = static_cast<unsigned>(insts);
        break;
      }

      if(target_call == nullptr)
        break;

      bool was_released = released_calls.erase(target_call);

      if(was_released)
      {
        target_call->removeFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE);
        target_call->removeFnAttr(Attribute::NoInline);
      }

      InlineFunctionInfo ifi{};

      if(InlineFunction(*target_call, ifi, /*MergeAttributes=*/true,
        /*CalleeAAR=*/nullptr, /*InsertLifetime=*/true,
        /*TrackInlineHistory=*/true).isSuccess())
      {
        inlines++;
        inlined_insts += target_insts;
        inlined_callees.push_back(target_callee);
        callee_inst_cache.clear();
        fn_inlined = true;
        any_changed = true;
        release_target_reach_calls();
      }
      else
      {
        if(was_released)
        {
          target_call->setIsNoInline();
          target_call->addFnAttr(Attribute::get(target_call->getContext(),
            PONY_ATTR_TARGET_REACH_NOINLINE));
        }

        failed_calls.insert(target_call);
      }
    }

    if(fn_inlined)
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
  }

  if(!any_changed)
    return PreservedAnalyses::all();

  PreservedAnalyses PA;
  PA.preserve<FunctionAnalysisManagerCGSCCProxy>();
  PA.preserveSet<AllAnalysesOn<Function>>();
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

  void erase(const Function* F)
  {
    cache.erase(F);
  }
};

static bool collect_compiler_used(const Module& M,
  SmallPtrSetImpl<const Function*>& used_fns)
{
  const GlobalVariable* gv = M.getNamedGlobal("llvm.compiler.used");

  if((gv == nullptr) || !gv->hasInitializer())
    return false;

  for(const Use& op : gv->getInitializer()->operands())
  {
    if(const auto* F = dyn_cast<Function>(op.get()->stripPointerCasts()))
      used_fns.insert(F);
  }

  return true;
}

// Extracts the linked target Function* from a single-operand metadata node,
// setting `allowed` to false for IPSCCP specialized clones outside
// llvm.compiler.used.
static Function* linked_target_from_metadata(const Function& F,
  const MDNode* node, bool has_compiler_used,
  const SmallPtrSetImpl<const Function*>& compiler_used, bool& allowed)
{
  allowed = !has_compiler_used || compiler_used.contains(&F);

  if(!allowed || (node == nullptr))
    return nullptr;

  auto* val = dyn_cast_or_null<ValueAsMetadata>(node->getOperand(0));
  return (val != nullptr) ? dyn_cast<Function>(val->getValue()) : nullptr;
}

static bool is_redirectable_copy_call(const CallBase& call, Function* callee,
  uint8_t cur_alloc, const DenseMap<Function*, Function*>& checked_copies)
{
  if((callee == nullptr) || call.hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE))
    return false;

  if(!checked_copies.contains(callee))
    return false;

  return !callee->hasFnAttribute(PONY_ATTR_NOALLOC) || (cur_alloc != 0);
}

static bool can_step_for_checked_redirect(const CallBase& call,
  const Function* callee, uint8_t cur_alloc)
{
  if((callee == nullptr) || call.hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE) ||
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

      if((call == nullptr) || call->hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE))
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

      if((call == nullptr) || call->hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE))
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

      if((call == nullptr) || call->hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE))
        continue;

      Function* callee = called_function(*call);

      if(callee == nullptr)
        continue;

      if(Function* copy = private_copies.lookup(callee))
        call->setCalledOperand(copy);
    }
  }
}

static bool has_resolve_work(Module& M, bool& has_target_reach)
{
  bool has_work = false;
  bool has_local_noalloc = false;

  for(Function& F : M)
  {
    if(F.hasMetadata(PONY_MD_NOALLOC_CHECKED_COPY) ||
      F.hasMetadata(PONY_MD_NOALLOC_VERSION) ||
      F.hasMetadata(PONY_MD_NOALLOC_UNCHECKED) ||
      F.hasFnAttribute(PONY_ATTR_HELD_CHECKED) ||
      F.hasFnAttribute(PONY_ATTR_CHECKED_ONLY))
    {
      has_work = true;
      break;
    }

    if(is_local_noalloc(F))
      has_local_noalloc = true;
  }

  if(has_work)
  {
    // Strip any PONY_ATTR_TARGET_REACH_NOINLINE in the single cleanup walk.
    has_target_reach = true;
    return true;
  }

  if(!has_local_noalloc)
    return false;

  for(Function& F : M)
  {
    if(!is_local_noalloc(F))
      continue;

    for(Instruction& inst : instructions(F))
    {
      if(auto* call = dyn_cast<CallBase>(&inst))
      {
        if(call->hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE))
        {
          has_target_reach = true;
          return true;
        }
      }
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
  auto register_copy = [&](Function& copy, const char* md_kind,
    bool is_version)
  {
    MDNode* node = copy.getMetadata(md_kind);

    if(node == nullptr)
      return;

    bool allowed = false;
    Function* orig = linked_target_from_metadata(copy, node, has_compiler_used,
      compiler_used, allowed);

    if((orig != nullptr) &&
      (orig->getFunctionType() == copy.getFunctionType()))
    {
      checked_copies.try_emplace(orig, &copy);

      if(is_version)
        versioned_origs.insert(orig);
    }
  };

  for(Function& F : M)
  {
    register_copy(F, PONY_MD_NOALLOC_CHECKED_COPY, false);
    register_copy(F, PONY_MD_NOALLOC_VERSION, true);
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
        !cb->hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE) &&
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

  // Prune originals with no remaining direct callers before running
  // compute_unchecked_reachable and the later graph walks.
  SmallVector<Function*, 8> unused_origs;

  for(const auto& entry : checked_copies)
  {
    Function* orig = entry.first;
    Function* copy = entry.second;
    bool has_direct_caller = any_of(orig->users(), [&](const User* user) {
      const auto* cb = dyn_cast<CallBase>(user);
      return (cb != nullptr) && (called_function(*cb) == orig) &&
        (cb->getFunction() != copy) &&
        !cb->hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE);
    });

    if(!has_direct_caller)
      unused_origs.push_back(orig);
  }

  for(Function* orig : unused_origs)
    checked_copies.erase(orig);
}

static SmallPtrSet<Function*, 32> compute_unchecked_reachable(Module& M,
  const SmallSetVector<Function*, 32>& checked_roots)
{
  SmallPtrSet<Function*, 32> unchecked_reachable;
  SmallVector<Function*, 32> work;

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

static bool redirect_and_promote_checked_calls(Module& M,
  ModuleAnalysisManager& MAM,
  const SmallSetVector<Function*, 32>& checked_roots,
  const SmallPtrSetImpl<Function*>& unchecked_reachable,
  const DenseMap<Function*, Function*>& checked_copies,
  HeapAllocCache& has_heap_alloc)
{
  if(checked_roots.empty())
    return false;

  SmallPtrSet<Function*, 16> all_redirected;
  SmallSetVector<Function*, 32> checked_scope;
  const unsigned max_hops = checked_copies.size() + 2;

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

        if((call == nullptr) ||
          call->hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE))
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

        if((call == nullptr) ||
          call->hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE))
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

        if((copy == nullptr) || (copy == F))
          continue;

        call->setCalledOperand(copy);
        all_redirected.insert(F);
        hop_redirected = true;
      }
    }

    if(!hop_redirected)
      break;
  }

  if(all_redirected.empty())
    return false;

  // Only allocating functions in checked_scope that were redirected or can
  // transitively reach a redirected function can gain new stack promotions.
  DenseMap<Function*, SmallVector<Function*, 4>> scope_rev_callers;

  for(Function* F : checked_scope)
  {
    for(Instruction& inst : instructions(*F))
    {
      auto* call = dyn_cast<CallBase>(&inst);

      if((call == nullptr) || call->hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE))
        continue;

      Function* callee = called_function(*call);

      if((callee != nullptr) && checked_scope.contains(callee))
        scope_rev_callers[callee].push_back(F);
    }
  }

  SmallPtrSet<Function*, 32> affected(all_redirected.begin(),
    all_redirected.end());
  SmallVector<Function*, 32> affected_work(all_redirected.begin(),
    all_redirected.end());

  while(!affected_work.empty())
  {
    Function* fn = affected_work.pop_back_val();
    auto it = scope_rev_callers.find(fn);

    if(it == scope_rev_callers.end())
      continue;

    for(Function* caller : it->second)
    {
      if(affected.insert(caller).second)
        affected_work.push_back(caller);
    }
  }

  // Run callees before callers so HeapToStack inspects promoted callee bodies
  // first.
  SmallVector<Function*, 32> postorder;
  SmallPtrSet<Function*, 32> po_visited;

  auto dfs = [&](auto& self, Function* F) -> void
  {
    if(!po_visited.insert(F).second)
      return;

    for(Instruction& inst : instructions(*F))
    {
      auto* call = dyn_cast<CallBase>(&inst);

      if((call == nullptr) || call->hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE))
        continue;

      Function* callee = called_function(*call);

      if((callee != nullptr) && affected.contains(callee))
        self(self, callee);
    }

    postorder.push_back(F);
  };

  for(Function* F : checked_scope)
  {
    if(affected.contains(F))
      dfs(dfs, F);
  }

  auto& FAM =
    MAM.getResult<FunctionAnalysisManagerModuleProxy>(M).getManager();

  for(Function* F : postorder)
  {
    if(has_heap_alloc(F) && runHeapToStackOnFunction(*F, FAM))
      has_heap_alloc.erase(F);
  }

  return true;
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

    if(has_target_reach)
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
  bool has_target_reach = false;

  if(!has_resolve_work(M, has_target_reach))
    return PreservedAnalyses::all();

  SmallPtrSet<const Function*, 16> compiler_used;
  bool has_compiler_used = collect_compiler_used(M, compiler_used);

  DenseMap<Function*, Function*> checked_copies;
  SmallPtrSet<Function*, 8> versioned_origs;
  bool created_local_fallback = false;
  collect_checked_copies(M, has_compiler_used, compiler_used, checked_copies,
    versioned_origs, created_local_fallback);

  bool any_redirected = false;

  if(!checked_copies.empty())
  {
    HeapAllocCache has_heap_alloc;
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

    SmallPtrSet<Function*, 32> unchecked_reachable =
      compute_unchecked_reachable(M, checked_roots);
    version_unversioned_vts(M, unversioned_vts, checked_roots, checked_copies,
      has_heap_alloc);
    any_redirected = redirect_and_promote_checked_calls(M, MAM, checked_roots,
      unchecked_reachable, checked_copies, has_heap_alloc);
  }

  cleanup_checked_markers(M, MAM, has_compiler_used, compiler_used,
    has_target_reach, any_redirected || created_local_fallback);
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
