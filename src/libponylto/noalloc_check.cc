#include "noalloc_check.h"
#include "gc_calls.h"
#include "../common/lto_attributes.h"
#include "../common/lto_metadata.h"
#include "../common/runtime_names.h"

#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/IR/DiagnosticInfo.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Module.h>
#include <llvm/Transforms/IPO/GlobalDCE.h>
#include <llvm/Transforms/Utils/ModuleUtils.h>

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

// Whether LLVM can take a value of one type for a value of the other when it
// merges functions. It compares the elements of structs, which are our tuples.
static bool same_representation(Type* a, Type* b, const DataLayout& layout)
{
  auto* a_struct = dyn_cast<StructType>(a);
  auto* b_struct = dyn_cast<StructType>(b);

  if((a_struct == nullptr) || (b_struct == nullptr))
    return CastInst::isBitOrNoopPointerCastable(a, b, layout);

  if((a_struct->getNumElements() != b_struct->getNumElements()) ||
    (a_struct->isPacked() != b_struct->isPacked()))
    return false;

  for(unsigned i = 0; i < a_struct->getNumElements(); i++)
  {
    if(!same_representation(a_struct->getElementType(i),
      b_struct->getElementType(i), layout))
      return false;
  }

  return true;
}

// Whether an indirect call with the type `call` can turn out to be a call of a
// function with the type `target`. The types can differ for the reason above.
static bool can_be_target(FunctionType* call, FunctionType* target,
  const DataLayout& layout)
{
  if(call->getNumParams() != target->getNumParams())
    return false;

  for(unsigned i = 0; i < call->getNumParams(); i++)
  {
    if(!same_representation(call->getParamType(i), target->getParamType(i),
      layout))
      return false;
  }

  return true;
}

static const char* user_facing_name(StringRef name)
{
  if(name == "pony_alloc_msg")
    return "a message send";

  if(name == "pony_create")
    return "an actor creation";

  return "a heap allocation";
}

static const char* indirect_call_name(const CallBase& call)
{
  Attribute attr = call.getFnAttr(PONY_ATTR_VIRTUAL_CALL);

  if(!attr.isValid())
    return "an indirect call (bare lambda)";

  return attr.getValueAsString() == PONY_VIRTUAL_CALL_CAN_SEND ?
    "a message send" : "a virtual call that can allocate";
}

struct CacheEntry
{
  enum Status { NoAlloc, Allocates, Checking };

  Status status;
  CallBase* alloc_call;
  const char* alloc_description;
};

struct AllocInfo
{
  CallBase* call;
  const char* description;
};

static bool check_function(Function &F,
  DenseMap<Function*, CacheEntry> &cache, AllocInfo &found)
{
  auto it = cache.find(&F);

  if(it != cache.end())
  {
    if(it->second.status == CacheEntry::Checking)
      return false;

    if(it->second.status == CacheEntry::Allocates)
    {
      found.call = it->second.alloc_call;
      found.description = it->second.alloc_description;
      return true;
    }

    return false;
  }

  cache[&F] = {CacheEntry::Checking, nullptr, nullptr};

  for(auto &BB : F)
  {
    for(auto &I : BB)
    {
      auto *CB = dyn_cast<CallBase>(&I);

      if(CB == nullptr)
        continue;

      if(CB->hasFnAttr(PONY_ATTR_NOALLOC))
        continue;

      Function *callee = called_function(*CB);

      if(callee == nullptr)
      {
        found.call = CB;
        found.description = indirect_call_name(*CB);
        cache[&F] = {CacheEntry::Allocates, CB, found.description};
        return true;
      }

      if(pony::isAllocationFunction(callee))
      {
        found.call = CB;
        found.description = user_facing_name(callee->getName());
        cache[&F] = {CacheEntry::Allocates, CB, found.description};
        return true;
      }

      if(is_non_alloc_function(callee->getName()))
        continue;

      if(callee->isIntrinsic())
        continue;

      // A C function. With ThinLTO, a declaration can also be a Pony function
      // of another package that ThinLTO couldn't import, or that is only
      // reached through an indirect call. The check can't tell.
      if(callee->isDeclaration() ||
        !callee->hasFnAttribute(PONY_ATTR_GENERATED))
      {
        found.call = CB;
        found.description = "an FFI call";
        cache[&F] = {CacheEntry::Allocates, CB, found.description};
        return true;
      }

      if(check_function(*callee, cache, found))
      {
        cache[&F] = {CacheEntry::Allocates, found.call, found.description};
        return true;
      }
    }
  }

  cache[&F] = {CacheEntry::NoAlloc, nullptr, nullptr};
  return false;
}

} // anonymous namespace

namespace pony {

// Makes an imported function local to this module, which keeps its body.
static void make_local(Function& function)
{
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
    // An imported \noalloc\ function is checked in its own module.
    if(!F.isDeclarationForLinker() && F.hasFnAttribute(PONY_ATTR_NOALLOC) &&
      seen.insert(&F).second)
      work.push_back(&F);
  }

  bool changed = false;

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
        // PONY_ATTR_NOALLOC, each function that it can run has it too or can't
        // allocate, so only the functions with the attribute matter.
        bool noalloc = CB->hasFnAttr(PONY_ATTR_NOALLOC);

        if(!CB->isInlineAsm() && (noalloc ? noalloc_types : types).insert(
          CB->getFunctionType()).second)
        {
          for(auto &target : M)
          {
            if(!target.isDeclaration() && target.hasAddressTaken() &&
              target.hasFnAttribute(PONY_ATTR_GENERATED) &&
              (!noalloc || target.hasFnAttribute(PONY_ATTR_NOALLOC)) &&
              can_be_target(CB->getFunctionType(), target.getFunctionType(),
                M.getDataLayout()) &&
              seen.insert(&target).second)
              work.push_back(&target);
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

  return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();
}

PreservedAnalyses NoAllocCheck::run(Module &M, ModuleAnalysisManager &MAM)
{
  bool checked = false;
  DenseMap<Function*, CacheEntry> cache;

  for(auto &F : M)
  {
    if(F.isDeclaration())
      continue;

    if(!F.hasFnAttribute(PONY_ATTR_NOALLOC))
      continue;

    checked = true;
    AllocInfo found = {};

    if(check_function(F, cache, found))
    {
      std::string msg = "function '";
      msg += F.getName();
      msg += "' is marked \\noalloc\\ but performs ";
      msg += found.description;

      Twine twine(msg);
      DiagnosticInfoGeneric diag(found.call, twine, DS_Error);
      F.getContext().diagnose(diag);
    }
  }

  if(!checked)
    return PreservedAnalyses::all();

  // Codegen kept these functions only for this check.
  SmallPtrSet<GlobalVariable*, 4> tables;

  for(GlobalVariable &global : M.globals())
  {
    if(global.getMetadata(PONY_MD_NOALLOC_METHODS) && global.hasLocalLinkage())
      tables.insert(&global);
  }

  removeFromUsedLists(M, [&](Constant* value) {
    return tables.contains(dyn_cast<GlobalVariable>(value));
  });

  // This also deletes the tables, and the functions that nothing else uses.
  return GlobalDCEPass().run(M, MAM);
}

} // namespace pony
