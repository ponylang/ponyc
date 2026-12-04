#include "noalloc_check.h"
#include "../common/lto_attributes.h"

#include <llvm/IR/DiagnosticInfo.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Instructions.h>
#include <llvm/ADT/DenseMap.h>

using namespace llvm;

namespace {

static const char* const alloc_names[] = {
  "pony_alloc",
  "pony_alloc_small",
  "pony_alloc_large",
  "pony_alloc_small_shared_start",
  "pony_alloc_large_shared_start",
  "pony_alloc_final",
  "pony_alloc_small_final",
  "pony_alloc_large_final",
  "pony_realloc",
  "pony_alloc_msg",
  "pony_create",
};

static constexpr size_t alloc_names_count =
  sizeof(alloc_names) / sizeof(alloc_names[0]);

static bool is_alloc_function(StringRef name)
{
  for(size_t i = 0; i < alloc_names_count; i++)
  {
    if(name == alloc_names[i])
      return true;
  }

  return false;
}

// Runtime functions that never allocate on the Pony heap. Without runtime
// bitcode they are declarations, which would otherwise count as FFI calls.
// ponyint_gc_native_store and ponyint_gc_native_alias can set an actor flag,
// and ponyint_assert_fail runs only when a runtime assertion fails, before the
// program aborts. can_allocate in gc_calls.cc keeps a shorter list because its
// rule also counts memory writes, such as the flag.
static const char* const non_alloc_runtime_names[] = {
  "pony_ctx",
  "ponyint_assert_fail",
  "ponyint_gc_native_store",
  "ponyint_gc_native_alias",
};

static bool is_non_alloc_runtime_function(StringRef name)
{
  for(const char* runtime_name : non_alloc_runtime_names)
  {
    if(name == runtime_name)
      return true;
  }

  return false;
}

static const char* user_facing_name(StringRef name)
{
  if(name == "pony_alloc_msg")
    return "a message send";

  if(name == "pony_create")
    return "an actor creation";

  return "a heap allocation";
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

      Function *callee = CB->getCalledFunction();

      if(callee == nullptr)
      {
        found.call = CB;
        found.description = "an indirect call (bare lambda)";
        cache[&F] = {CacheEntry::Allocates, CB, found.description};
        return true;
      }

      if(is_alloc_function(callee->getName()))
      {
        found.call = CB;
        found.description = user_facing_name(callee->getName());
        cache[&F] = {CacheEntry::Allocates, CB, found.description};
        return true;
      }

      if(is_non_alloc_runtime_function(callee->getName()))
        continue;

      if(callee->isDeclaration())
      {
        if(callee->isIntrinsic())
          continue;

        found.call = CB;
        found.description = "an FFI call";
        cache[&F] = {CacheEntry::Allocates, CB, found.description};
        return true;
      }

      if(callee->hasFnAttribute(PONY_ATTR_NOALLOC))
        continue;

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

PreservedAnalyses NoAllocCheck::run(Module &M, ModuleAnalysisManager &)
{
  DenseMap<Function*, CacheEntry> cache;

  for(auto &F : M)
  {
    if(F.isDeclaration())
      continue;

    if(!F.hasFnAttribute(PONY_ATTR_NOALLOC))
      continue;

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

  return PreservedAnalyses::all();
}

} // namespace pony
