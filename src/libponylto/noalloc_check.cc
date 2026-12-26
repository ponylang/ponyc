#include "noalloc_check.h"
#include "gc_calls.h"
#include "../common/call_targets.h"
#include "../common/lto_attributes.h"
#include "../common/lto_metadata.h"
#include "../common/runtime_names.h"

#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/StringMap.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DiagnosticInfo.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Module.h>
#include <llvm/Transforms/IPO/GlobalDCE.h>
#include <llvm/Transforms/Utils/ModuleUtils.h>

#include <tuple>

using namespace llvm;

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

// Whether the check can skip a call that has PONY_ATTR_NOALLOC. LTO can find
// out what such a call runs. In a ThinLTO link, that can be the copy that
// make_local made of a virtual target, which has no check of its own.
static bool can_skip_call(const Function* callee)
{
  return (callee == nullptr) || callee->isDeclaration() ||
    !callee->hasFnAttribute(PONY_ATTR_GENERATED) ||
    callee->hasFnAttribute(PONY_ATTR_NEEDS_FFI) || has_own_check(*callee);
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
  explicit Checker(Module& module) : targets(find_virtual_targets(module)) {}

  bool check(Function& F, AllocInfo& found);

private:
  virtual_targets_t targets;
  DenseMap<Function*, CacheEntry> cache;
  SmallVector<Function*, 16> passed;

  bool check_function(Function& F, AllocInfo& found);
  bool check_call(CallBase& call, AllocInfo& found);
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

  for(Instruction& inst : instructions(F))
  {
    auto* call = dyn_cast<CallBase>(&inst);

    if((call == nullptr) || !check_call(*call, found))
      continue;

    if(F.hasFnAttribute(PONY_ATTR_FILLS_DEFAULTS))
      found.in_default = true;

    cache[&F] = {CacheEntry::Allocates, found};
    return true;
  }

  cache[&F] = {CacheEntry::NoAlloc, {}};
  passed.push_back(&F);
  return false;
}

bool Checker::check_call(CallBase& call, AllocInfo& found)
{
  Function* callee = called_function(call);

  if(call.hasFnAttr(PONY_ATTR_NEEDS_FFI) ||
    (call.hasFnAttr(PONY_ATTR_NOALLOC) && can_skip_call(callee)))
    return false;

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

  function.replaceUsesWithIf(original, [](Use& use) {
    auto* call = dyn_cast<CallBase>(use.getUser());
    return (call == nullptr) || !call->isCallee(&use);
  });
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

      if((callee != nullptr) && CB->hasFnAttr(PONY_ATTR_NOALLOC))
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
        // C functions that it calls, in one step. If the call has
        // PONY_ATTR_NOALLOC, each function that it can run has its own check,
        // has PONY_ATTR_NEEDS_FFI (which carries noinline), only traps, or
        // can't allocate, so only the functions with their own check matter.
        bool noalloc = CB->hasFnAttr(PONY_ATTR_NOALLOC);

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

  // The module of a \noalloc\ function checks it, with what LTO finds out about
  // the functions that it calls there. Inlined into this module, it can call
  // other versions of them, and need an allocation that the check didn't see.
  // That's fine in a function that this module checks. Everywhere else, keep
  // the call, unless there's nothing to find.
  Checker checker(M);
  SmallPtrSet<Function*, 8> to_keep;

  for(auto &F : M)
  {
    AllocInfo found = {};

    if(F.hasAvailableExternallyLinkage() &&
      F.hasFnAttribute(PONY_ATTR_NOALLOC) && checker.check(F, found))
      to_keep.insert(&F);
  }

  if(to_keep.empty())
    return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();

  for(auto &F : M)
  {
    if(F.isDeclaration() || (!F.isDeclarationForLinker() && has_own_check(F)))
      continue;

    for(auto &I : instructions(F))
    {
      auto *CB = dyn_cast<CallBase>(&I);

      if((CB == nullptr) || CB->isNoInline())
        continue;

      Function *callee = called_function(*CB);
      bool keep = (callee != nullptr) && to_keep.contains(callee);

      // LTO can still find the function that an indirect call runs.
      if((callee == nullptr) && CB->isIndirectCall())
        keep = any_of(to_keep, [&](Function* target) {
          return can_be_target(CB->getFunctionType(),
            target->getFunctionType(), M.getDataLayout()); });

      if(keep)
      {
        CB->removeFnAttr(Attribute::AlwaysInline);
        CB->setIsNoInline();
        changed = true;
      }
    }
  }

  return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();
}

PreservedAnalyses NoAllocCheck::run(Module &M, ModuleAnalysisManager &MAM)
{
  Checker checker(M);

  for(auto &F : M)
  {
    if(F.isDeclaration())
      continue;

    if(!has_own_check(F))
      continue;

    AllocInfo found = {};

    if(checker.check(F, found))
    {
      StringRef name = F.getName();

      if(!F.hasFnAttribute(PONY_ATTR_NOALLOC))
        std::tie(name, found.target) = F.getFnAttribute(
          PONY_ATTR_VIRTUAL_TARGET).getValueAsString().split(' ');

      std::string msg = "function '";
      msg += name;
      msg += "' is marked \\noalloc\\ but performs ";
      msg += found.description;

      if(!found.target.empty())
      {
        msg += " in '";
        msg += found.target;
        msg += "', which a virtual call can run";
      }

      if(found.in_default)
        msg += ". A call that omits arguments runs the default arguments, and "
          "converts the other arguments and the result. None of that is "
          "allowed to allocate here. If a default argument allocates, write "
          "the argument in the call";

      Twine twine(msg);
      DiagnosticInfoGeneric diag(found.call, twine, DS_Error);
      F.getContext().diagnose(diag);
    }
  }

  // Codegen kept these functions only for this check.
  SmallPtrSet<GlobalVariable*, 4> tables;

  for(GlobalVariable &global : M.globals())
  {
    if((global.getMetadata(PONY_MD_NOALLOC_METHODS) ||
      global.getMetadata(PONY_MD_VIRTUAL_TARGETS)) && global.hasLocalLinkage())
      tables.insert(&global);
  }

  if(tables.empty())
    return PreservedAnalyses::all();

  removeFromUsedLists(M, [&](Constant* value) {
    return tables.contains(dyn_cast<GlobalVariable>(value));
  });

  // This also deletes the tables, and the functions that nothing else uses.
  return GlobalDCEPass().run(M, MAM);
}

} // namespace pony
