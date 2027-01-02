#ifndef PONY_COMMON_GC_CALL_REDIRECT_H
#define PONY_COMMON_GC_CALL_REDIRECT_H

#include "lto_attributes.h"
#include "lto_metadata.h"
#include "runtime_names.h"

#include <cassert>
#include <optional>
#include <utility>

#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/STLFunctionalExtras.h>
#include <llvm/ADT/SetVector.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/ADT/StringMap.h>
#include <llvm/Analysis/ValueTracking.h>
#include <llvm/IR/AttributeMask.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/InlineAsm.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/IR/Metadata.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/ValueHandle.h>
#include <llvm/Transforms/Utils/Local.h>

namespace pony {
namespace gc_redirect {

inline bool is_gc_root_borrow(const llvm::CallBase& call)
{
  if(!call.getAttributes().hasFnAttr(PONY_ATTR_GC_BORROW) ||
    call.arg_size() != 1 || call.hasOperandBundles() ||
    !call.getType()->isPointerTy() ||
    call.getType() != call.getArgOperand(0)->getType())
    return false;
  auto* identity = llvm::dyn_cast<llvm::InlineAsm>(call.getCalledOperand());
  return identity != nullptr && identity->hasSideEffects() &&
    identity->getAsmString().empty() &&
    identity->getConstraintString() == "=r,0";
}

inline bool is_gc_record(const llvm::CallBase& call)
{
  if(!call.getAttributes().hasFnAttr(PONY_ATTR_GC_RECORD) ||
    call.arg_size() != 1 || call.hasOperandBundles() ||
    !call.getType()->isPointerTy() ||
    call.getType() != call.getArgOperand(0)->getType())
    return false;
  auto* identity = llvm::dyn_cast<llvm::InlineAsm>(call.getCalledOperand());
  return identity != nullptr && !identity->hasSideEffects() &&
    identity->getAsmString().empty() &&
    identity->getConstraintString() == "=r,0";
}

inline bool is_gc_finish_roots(const llvm::Function* callee)
{
  return callee != nullptr && callee->hasFnAttribute(PONY_ATTR_GC_FINISH_ROOTS);
}

// Keep "ponyint_gc_finish" in sync with PONY_NOINLINE ponyint_gc_finish in
// src/libponyrt/gc/marklocal.c. Renaming or inlining it removes the call from
// IR, so GC call redirection and LTO passes stop matching collection ends.
inline bool is_gc_collection_end(const llvm::Function* callee)
{
  return callee != nullptr &&
    (is_gc_finish_roots(callee) || callee->getName() == "ponyint_gc_finish");
}

inline bool is_gc_poll(const llvm::Function* callee)
{
  return callee != nullptr && callee->getName() == "ponyint_gc_poll";
}

// Keep the "ponyint_gc_begin_mark" name match in sync with static
// PONY_NOINLINE ponyint_gc_begin_mark in src/libponyrt/gc/marklocal.c (ThinLTO
// can promote it to ponyint_gc_begin_mark.llvm.<hash>). Changing the name or
// removing PONY_NOINLINE hides an inlined poll from the LTO passes. They then
// keep polls that they could remove, and leave objects on the heap.
inline bool is_gc_begin_mark(const llvm::Function* callee)
{
  if(callee == nullptr)
    return false;
  llvm::StringRef name = callee->getName();
  return name == "ponyint_gc_begin_mark" ||
    name.starts_with("ponyint_gc_begin_mark.");
}

inline bool is_allocation_function(const llvm::Function* callee)
{
  static const char* const names[] = {
    PONY_HEAP_ALLOC_NAMES,
    "pony_realloc",
    "pony_alloc_msg",
    "pony_create",
  };
  if(callee == nullptr)
    return false;
  for(const char* name : names)
  {
    if(callee->getName() == name)
      return true;
  }
  return false;
}

namespace detail {

inline bool is_non_alloc_gc_helper(const llvm::Function* callee)
{
  return callee->getName() == "ponyint_assert_fail" ||
    callee->getName() == "pony_ctx" ||
    callee->getName() == PONY_GC_ACTOR_NAME ||
    callee->getName() == PONY_GC_HAS_STACK_NAME ||
    callee->hasFnAttribute(PONY_ATTR_GC_ACTOR_COPY) ||
    callee->hasFnAttribute(PONY_ATTR_PONY_CTX_COPY);
}

// LLVM's isInterposable() checks Attribute::NoIPA only on definitions, not on
// declarations. De-refinable definitions without noipa (available_externally,
// linkonce_odr, weak_odr, nobuiltin) return false from both isInterposable()
// and this helper; callers requiring an exact definition must check
// hasExactDefinition() separately (or use is_exact_known_def).
inline bool is_interposable_or_noipa(const llvm::Function* fn)
{
  return fn->isInterposable() || fn->hasFnAttribute(llvm::Attribute::NoIPA);
}

inline bool has_matching_signature(const llvm::Function* a,
  const llvm::Function* b)
{
  return a->getFunctionType() == b->getFunctionType() &&
    a->getAddressSpace() == b->getAddressSpace();
}

} // namespace detail

// Whether `fn` is a function of another package that ponyc proved
// allocation-free there. ThinLTO can import its body.
inline bool is_alloc_free_import(const llvm::Function* fn)
{
  return (fn->isDeclaration() || fn->hasAvailableExternallyLinkage()) &&
    fn->hasFnAttribute(PONY_ATTR_GC_ALLOC_FREE) &&
    !detail::is_interposable_or_noipa(fn);
}

// Whether an attribute proves that nothing in `fn` can allocate from the
// actor's heap or request a collection.
inline bool is_marked_never_due(const llvm::Function* fn)
{
  return fn->hasFnAttribute(PONY_ATTR_GC_NEVER_DUE) || is_alloc_free_import(fn);
}

// Maps non-local symbol names across per-package modules into three states:
// External (no non-local, non-available_externally definition), Ambiguous
// (defined more than once, non-exact, or noipa), and Unique (one exact
// non-local definition).
class DefinitionTable
{
public:
  enum class State
  {
    External,
    Ambiguous,
    Unique
  };

  struct Lookup
  {
    State state;
    llvm::Function* def;
  };

  void record(llvm::Function& f)
  {
    if(f.isDeclaration() || f.getName().empty() || f.hasLocalLinkage() ||
      f.hasAvailableExternallyLinkage())
      return;
    auto [it, inserted] = entries.try_emplace(f.getName(), &f);
    if(!inserted || !f.hasExactDefinition() ||
      detail::is_interposable_or_noipa(&f))
      it->second = nullptr;
  }

  Lookup classify(llvm::StringRef name) const
  {
    auto it = entries.find(name);
    if(it == entries.end())
      return {State::External, nullptr};
    if(it->second == nullptr)
      return {State::Ambiguous, nullptr};
    return {State::Unique, it->second};
  }

  llvm::Function* lookup_unique(llvm::StringRef name) const
  {
    return entries.lookup(name);
  }

private:
  llvm::StringMap<llvm::Function*> entries;
};

inline bool is_matching_decl(const llvm::Function* decl,
  const llvm::Function* def)
{
  return decl->isDeclaration() && !detail::is_interposable_or_noipa(decl) &&
    detail::has_matching_signature(decl, def);
}

inline bool is_exact_known_def(const llvm::Function* fn,
  const DefinitionTable* definitions)
{
  if(!fn->hasExactDefinition() || detail::is_interposable_or_noipa(fn))
    return false;
  if(definitions != nullptr && !fn->hasLocalLinkage())
    return !fn->getName().empty() &&
      definitions->lookup_unique(fn->getName()) == fn;
  return true;
}

// Cross-module lookup tables for multi-module GC redirection. `decls_by_name`
// must index every declaration across the participating modules; redirection
// appends newly synthesized ordinary-method declarations to it in place.
struct CrossModuleContext
{
  const DefinitionTable& definitions;
  llvm::StringMap<llvm::SmallVector<llvm::Function*, 4>>& decls_by_name;
};

namespace detail {

inline bool is_pointer_derivation(const llvm::Instruction* inst)
{
  if(!inst->getType()->isPointerTy())
    return false;
  if(auto* call = llvm::dyn_cast<llvm::CallInst>(inst))
    return is_gc_record(*call);
  return llvm::isa<llvm::GetElementPtrInst>(inst) ||
    llvm::isa<llvm::BitCastInst>(inst) ||
    llvm::isa<llvm::AddrSpaceCastInst>(inst) ||
    llvm::isa<llvm::PHINode>(inst) || llvm::isa<llvm::SelectInst>(inst);
}

inline bool is_pointer_derivation_use(const llvm::Use& u)
{
  auto* user = llvm::dyn_cast<llvm::Instruction>(u.getUser());
  if(user == nullptr || !is_pointer_derivation(user))
    return false;
  if(auto* gep = llvm::dyn_cast<llvm::GetElementPtrInst>(user))
    return u.getOperandNo() == gep->getPointerOperandIndex();
  if(llvm::isa<llvm::SelectInst>(user))
    return u.getOperandNo() != 0;
  if(auto* call = llvm::dyn_cast<llvm::CallInst>(user))
    return call->isArgOperand(&u);
  return true;
}

template<typename Fn>
inline void for_each_pointer_base(llvm::Instruction* inst, Fn&& fn)
{
  if(auto* call = llvm::dyn_cast<llvm::CallInst>(inst))
  {
    if(is_gc_record(*call))
      fn(call->getArgOperand(0));
  }
  else if(auto* gep = llvm::dyn_cast<llvm::GetElementPtrInst>(inst))
  {
    fn(gep->getPointerOperand());
  }
  else if(llvm::isa<llvm::BitCastInst>(inst) ||
    llvm::isa<llvm::AddrSpaceCastInst>(inst))
  {
    fn(inst->getOperand(0));
  }
  else if(auto* phi = llvm::dyn_cast<llvm::PHINode>(inst))
  {
    for(llvm::Value* incoming : phi->incoming_values())
      fn(incoming);
  }
  else if(auto* sel = llvm::dyn_cast<llvm::SelectInst>(inst))
  {
    fn(sel->getTrueValue());
    fn(sel->getFalseValue());
  }
}

inline void collect_constant_refs(llvm::Constant* root,
  llvm::SmallVectorImpl<llvm::WeakTrackingVH>& dead_fns,
  llvm::SmallVectorImpl<llvm::WeakTrackingVH>& dead_const_globals)
{
  llvm::SmallPtrSet<llvm::Constant*, 16> visited;
  llvm::SmallVector<llvm::Constant*, 16> work{root};
  while(!work.empty())
  {
    llvm::Constant* c = work.pop_back_val();
    if(!visited.insert(c).second)
      continue;
    if(auto* f = llvm::dyn_cast<llvm::Function>(c))
    {
      if(!f->isDeclaration() && f->hasLocalLinkage())
        dead_fns.push_back(f);
      continue;
    }
    if(auto* gv = llvm::dyn_cast<llvm::GlobalVariable>(c))
    {
      if(gv->hasLocalLinkage() && gv->isConstant() && gv->hasInitializer())
        dead_const_globals.push_back(gv);
      continue;
    }
    if(llvm::isa<llvm::ConstantAggregate>(c) ||
      llvm::isa<llvm::ConstantExpr>(c))
    {
      for(const llvm::Use& op : c->operands())
        work.push_back(llvm::cast<llvm::Constant>(op.get()));
    }
  }
}

inline bool try_erase_write_only_allocas(llvm::AllocaInst* seed,
  llvm::SmallVectorImpl<llvm::WeakTrackingVH>& value_worklist,
  llvm::SmallVectorImpl<llvm::WeakTrackingVH>& dead_fns,
  llvm::SmallVectorImpl<llvm::WeakTrackingVH>& dead_const_globals)
{
  if(seed->isSwiftError() || seed->isUsedWithInAlloca())
    return false;

  llvm::SmallVector<llvm::AllocaInst*, 4> component_allocas{seed};
  llvm::SmallPtrSet<llvm::Value*, 16> ptr_set{seed};
  llvm::SmallPtrSet<llvm::Value*, 16> backward_visited;
  llvm::SmallVector<llvm::Value*, 8> forward_work{seed};
  llvm::SmallVector<llvm::Value*, 8> backward_work;
  llvm::SmallVector<llvm::Instruction*, 8> derived;
  llvm::SmallSetVector<llvm::Instruction*, 8> leaf_writes;

  auto add_derived = [&](llvm::Instruction* inst) {
    if(ptr_set.insert(inst).second)
    {
      forward_work.push_back(inst);
      derived.push_back(inst);
    }
  };

  while(!forward_work.empty() || !backward_work.empty())
  {
    while(!forward_work.empty())
    {
      llvm::Value* ptr = forward_work.pop_back_val();
      for(const llvm::Use& u : ptr->uses())
      {
        auto* user = llvm::dyn_cast<llvm::Instruction>(u.getUser());
        if(user == nullptr)
          return false;
        if(is_pointer_derivation_use(u))
        {
          add_derived(user);
          continue;
        }
        if(auto* lt = llvm::dyn_cast<llvm::LifetimeIntrinsic>(user))
        {
          if(!lt->isArgOperand(&u) || lt->hasOperandBundles())
            return false;
          backward_work.push_back(ptr);
          leaf_writes.insert(lt);
          continue;
        }
        if(auto* si = llvm::dyn_cast<llvm::StoreInst>(user))
        {
          if(!si->isSimple())
            return false;
          if(u.getOperandNo() != si->getPointerOperandIndex() &&
            llvm::isa<llvm::UndefValue>(si->getPointerOperand()))
            return false;
          backward_work.push_back(si->getPointerOperand());
          leaf_writes.insert(si);
          continue;
        }
        if(auto* mi = llvm::dyn_cast<llvm::MemIntrinsic>(user))
        {
          // Any source use of an alloca or derived pointer fails the
          // destination check because source and destination are distinct Uses.
          if(mi->isVolatile() || mi->hasOperandBundles() ||
            &u != &mi->getRawDestUse())
            return false;
          backward_work.push_back(mi->getRawDest());
          leaf_writes.insert(mi);
          continue;
        }
        return false;
      }
    }

    while(!backward_work.empty())
    {
      llvm::Value* v = backward_work.pop_back_val();
      if(llvm::isa<llvm::UndefValue>(v) || !backward_visited.insert(v).second)
        continue;
      if(auto* a = llvm::dyn_cast<llvm::AllocaInst>(v))
      {
        if(a->isSwiftError() || a->isUsedWithInAlloca())
          return false;
        if(ptr_set.insert(a).second)
        {
          component_allocas.push_back(a);
          forward_work.push_back(a);
        }
        continue;
      }
      if(auto* inst = llvm::dyn_cast<llvm::Instruction>(v))
      {
        if(is_pointer_derivation(inst))
        {
          add_derived(inst);
          for_each_pointer_base(inst, [&](llvm::Value* base) {
            backward_work.push_back(base);
          });
          continue;
        }
      }
      return false;
    }
  }

  auto collect_operands = [&](llvm::Instruction* inst) {
    for(llvm::Value* op : inst->operands())
    {
      if(ptr_set.contains(op))
        continue;
      if(llvm::isa<llvm::Instruction>(op))
        value_worklist.push_back(op);
      else if(auto* c = llvm::dyn_cast<llvm::Constant>(op))
        collect_constant_refs(c, dead_fns, dead_const_globals);
    }
  };

  for(llvm::Instruction* write : leaf_writes)
    collect_operands(write);
  for(llvm::Instruction* inst : derived)
    collect_operands(inst);
  for(llvm::AllocaInst* alloca : component_allocas)
  {
    if(llvm::isa<llvm::Instruction>(alloca->getArraySize()))
      value_worklist.push_back(alloca->getArraySize());
  }

  for(llvm::Instruction* write : leaf_writes)
    write->eraseFromParent();
  // Drop references before erasing: `derived` is in discovery order and can
  // contain chains or cyclic PHINodes with internal uses.
  for(llvm::Instruction* inst : derived)
    inst->dropAllReferences();
  for(llvm::Instruction* inst : derived)
  {
    assert(inst->use_empty());
    inst->eraseFromParent();
  }
  for(llvm::AllocaInst* alloca : component_allocas)
  {
    assert(alloca->use_empty());
    alloca->eraseFromParent();
  }
  return true;
}

inline void collect_underlying_allocas(llvm::Instruction* root,
  llvm::SmallVectorImpl<llvm::WeakTrackingVH>& alloca_worklist)
{
  llvm::SmallPtrSet<llvm::Value*, 16> visited;
  llvm::SmallVector<llvm::Value*, 8> work{root};
  while(!work.empty())
  {
    llvm::Value* v = work.pop_back_val();
    if(v == nullptr || !visited.insert(v).second)
      continue;
    if(auto* alloca = llvm::dyn_cast<llvm::AllocaInst>(v))
    {
      alloca_worklist.push_back(alloca);
      continue;
    }
    auto* inst = llvm::dyn_cast<llvm::Instruction>(v);
    if(inst != nullptr && is_pointer_derivation(inst))
      for_each_pointer_base(inst, [&](llvm::Value* base) {
        work.push_back(base);
      });
  }
}

inline void seed_dead_forwarding_leaves(llvm::CallInst* record,
  llvm::SmallVectorImpl<llvm::WeakTrackingVH>& value_worklist)
{
  llvm::SmallPtrSet<llvm::Instruction*, 8> seen;
  llvm::SmallVector<llvm::Instruction*, 8> work{record};
  while(!work.empty())
  {
    llvm::Instruction* cur = work.pop_back_val();
    for(llvm::User* user : cur->users())
    {
      auto* inst = llvm::dyn_cast<llvm::Instruction>(user);
      if(inst == nullptr || !is_pointer_derivation(inst) ||
        !seen.insert(inst).second)
        continue;
      if(inst->use_empty())
        value_worklist.push_back(inst);
      else
        work.push_back(inst);
    }
  }
}

// Whether an instruction in `f` that writes to `address` can write state that a
// collection depends on. A write to the function's own stack slot can't. When
// `early` is set, link-time inlining hasn't run, so a Pony function contains no
// runtime code, and its own writes can't either. Later, it can contain runtime
// code.
inline bool can_write_gc_state(const llvm::Function& f,
  const llvm::Value* address, bool early)
{
  if(early && f.getMetadata(PONY_MD_ABI) != nullptr)
    return false;
  return !llvm::isa<llvm::AllocaInst>(llvm::getUnderlyingObject(address));
}

// Whether MergeFunctions (FunctionComparator::cmpTypes) compares `a` and `b`
// as equivalent.
inline bool compatible_merged_type(llvm::Type* a, llvm::Type* b,
  const llvm::DataLayout& dl)
{
  if(a == b)
    return true;
  if(auto* pa = llvm::dyn_cast<llvm::PointerType>(a))
  {
    return pa->getAddressSpace() == 0 &&
      b->isIntegerTy(dl.getPointerSizeInBits(0));
  }
  if(auto* pb = llvm::dyn_cast<llvm::PointerType>(b))
  {
    return pb->getAddressSpace() == 0 &&
      a->isIntegerTy(dl.getPointerSizeInBits(0));
  }
  if(auto* sa = llvm::dyn_cast<llvm::StructType>(a))
  {
    auto* sb = llvm::dyn_cast<llvm::StructType>(b);
    if(sb == nullptr || sa->isOpaque() || sb->isOpaque() ||
      sa->isPacked() != sb->isPacked() ||
      sa->getNumElements() != sb->getNumElements())
      return false;
    for(unsigned i = 0; i < sa->getNumElements(); i++)
    {
      if(!compatible_merged_type(sa->getElementType(i), sb->getElementType(i),
        dl))
        return false;
    }
    return true;
  }
  if(auto* aa = llvm::dyn_cast<llvm::ArrayType>(a))
  {
    auto* ab = llvm::dyn_cast<llvm::ArrayType>(b);
    return ab != nullptr && aa->getNumElements() == ab->getNumElements() &&
      compatible_merged_type(aa->getElementType(), ab->getElementType(), dl);
  }
  if(auto* va = llvm::dyn_cast<llvm::VectorType>(a))
  {
    auto* vb = llvm::dyn_cast<llvm::VectorType>(b);
    return vb != nullptr && va->getElementCount() == vb->getElementCount() &&
      compatible_merged_type(va->getElementType(), vb->getElementType(), dl);
  }
  return false;
}

// Resolves a direct call whose call-site FunctionType differs from its
// defined callee's FunctionType because MergeFunctions rewrote the callee to
// an ABI-equivalent survivor.
inline llvm::Function* merged_direct_callee(const llvm::CallBase& call,
  const llvm::DataLayout& dl)
{
  auto* callee = llvm::dyn_cast<llvm::Function>(call.getCalledOperand());
  if(callee == nullptr || callee->isDeclaration() ||
    is_interposable_or_noipa(callee) ||
    callee->isIntrinsic() || call.getFunctionType()->isVarArg() ||
    callee->isVarArg() || call.arg_size() != callee->arg_size() ||
    call.getCallingConv() != callee->getCallingConv())
    return nullptr;
  if(!compatible_merged_type(call.getType(), callee->getReturnType(), dl))
    return nullptr;
  for(unsigned i = 0; i < call.arg_size(); i++)
  {
    if(!compatible_merged_type(call.getArgOperand(i)->getType(),
      callee->getArg(i)->getType(), dl))
      return nullptr;
  }
  return callee;
}

inline bool is_rejected_collecting(const llvm::Function* fn,
  const llvm::SmallPtrSetImpl<const llvm::Function*>* reject_collecting)
{
  return reject_collecting != nullptr &&
    (fn->hasFnAttribute(PONY_ATTR_GC_COLLECTING) ||
      reject_collecting->contains(fn));
}

// Also looks inside struct, array and vector constants.
inline bool contains_poison_or_undef(const llvm::Constant* value)
{
  if(llvm::isa<llvm::UndefValue>(value))
    return true;
  if(auto* aggregate = llvm::dyn_cast<llvm::ConstantAggregate>(value))
  {
    for(const llvm::Use& element : aggregate->operands())
      if(contains_poison_or_undef(llvm::cast<llvm::Constant>(element.get())))
        return true;
  }
  return false;
}

inline bool passes_poison_or_undef(llvm::CallInst& call, unsigned i)
{
  auto* operand = llvm::dyn_cast<llvm::Constant>(call.getArgOperand(i));
  return operand != nullptr && contains_poison_or_undef(operand);
}

struct MeaninglessArgument
{
  unsigned index;
  bool poisoned;
};

struct UnusedParamTargets
{
  llvm::SmallVector<std::pair<llvm::Function*, unsigned>, 2> params;
  llvm::SmallVector<std::pair<llvm::CallBase*, unsigned>, 2> call_args;
  llvm::SmallVector<llvm::Value*, 2> metadata_values;
};

struct UnusedParamCacheEntry
{
  enum class State
  {
    Unchecked,
    Used,
    Unused
  };
  State state = State::Unchecked;
  UnusedParamTargets targets;
};

inline bool has_non_strippable_abi_attr(const llvm::AttributeList& attrs,
  unsigned arg_no)
{
  return attrs.hasParamAttr(arg_no, llvm::Attribute::ByRef) ||
    attrs.hasParamAttr(arg_no, llvm::Attribute::ByVal) ||
    attrs.hasParamAttr(arg_no, llvm::Attribute::InAlloca) ||
    attrs.hasParamAttr(arg_no, llvm::Attribute::Preallocated) ||
    attrs.hasParamAttr(arg_no, llvm::Attribute::StructRet) ||
    attrs.hasParamAttr(arg_no, llvm::Attribute::SwiftError);
}

// Proves that `param` is never read, directly or through forwarding calls such
// as MergeFunctions thunks, and collects every parameter and forwarding call
// argument whose UB-implying attributes must be dropped on redirect.
inline bool collect_unused_param_targets(llvm::Argument& param,
  const llvm::DataLayout& dl, const DefinitionTable* definitions,
  UnusedParamTargets& targets)
{
  llvm::Function* root_fn = param.getParent();
  if(!is_exact_known_def(root_fn, definitions) ||
    has_non_strippable_abi_attr(root_fn->getAttributes(), param.getArgNo()))
    return false;
  if(param.use_empty())
  {
    targets.params.push_back({root_fn, param.getArgNo()});
    if(param.isUsedByMetadata())
      targets.metadata_values.push_back(&param);
    return true;
  }

  llvm::SmallPtrSet<llvm::Value*, 16> visited{&param};
  llvm::SmallVector<llvm::Value*, 8> work{&param};
  while(!work.empty())
  {
    llvm::Value* v = work.pop_back_val();
    if(auto* arg = llvm::dyn_cast<llvm::Argument>(v))
      targets.params.push_back({arg->getParent(), arg->getArgNo()});
    if(v->isUsedByMetadata())
      targets.metadata_values.push_back(v);

    for(const llvm::Use& u : v->uses())
    {
      auto* user = llvm::dyn_cast<llvm::Instruction>(u.getUser());
      if(user == nullptr)
        return false;
      if(llvm::isa<llvm::PtrToIntInst>(user) ||
        llvm::isa<llvm::IntToPtrInst>(user) ||
        llvm::isa<llvm::BitCastInst>(user) ||
        llvm::isa<llvm::ExtractValueInst>(user) ||
        llvm::isa<llvm::InsertValueInst>(user))
      {
        if(visited.insert(user).second)
          work.push_back(user);
        continue;
      }
      auto* call = llvm::dyn_cast<llvm::CallBase>(user);
      if(call == nullptr || !call->isArgOperand(&u) || call->isMustTailCall())
        return false;
      unsigned arg_no = call->getArgOperandNo(&u);
      llvm::Function* callee = call->getCalledFunction();
      if(callee == nullptr)
        callee = merged_direct_callee(*call, dl);
      if(callee == nullptr || !is_exact_known_def(callee, definitions) ||
        callee->isIntrinsic() ||
        call->getFunctionType()->isVarArg() || callee->isVarArg() ||
        call->getCallingConv() != callee->getCallingConv() ||
        arg_no >= callee->arg_size() ||
        has_non_strippable_abi_attr(call->getAttributes(), arg_no) ||
        has_non_strippable_abi_attr(callee->getAttributes(), arg_no))
        return false;
      targets.call_args.push_back({call, arg_no});
      llvm::Argument* callee_arg = callee->getArg(arg_no);
      if(visited.insert(callee_arg).second)
        work.push_back(callee_arg);
    }
  }
  return true;
}

// A call's argument for a parameter is meaningless when it is poison or undef,
// also inside an aggregate constant, or when `collecting` doesn't use that
// parameter: once `collecting` doesn't use a parameter, LLVM may pass any
// value there, and dead-argument elimination passes poison. Returns
// std::nullopt when `call` gives a meaningless argument to a parameter that
// `ordinary` reads (directly or through a forwarding call); `call` can't be
// redirected. Otherwise returns each unused parameter with a meaningless
// argument and whether that argument is poison or undef.
inline std::optional<llvm::SmallVector<MeaninglessArgument, 2>>
attributes_to_drop_on_redirect(llvm::CallInst& call, llvm::Function& collecting,
  llvm::Function& ordinary, const llvm::DataLayout& dl,
  const DefinitionTable* definitions,
  llvm::SmallVectorImpl<UnusedParamCacheEntry>& cached_unused)
{
  llvm::SmallVector<MeaninglessArgument, 2> meaningless_unused;
  for(llvm::Argument& param : ordinary.args())
  {
    unsigned i = param.getArgNo();
    bool poisoned = passes_poison_or_undef(call, i);
    if(!poisoned && !collecting.getArg(i)->use_empty())
      continue;
    UnusedParamCacheEntry& entry = cached_unused[i];
    if(entry.state == UnusedParamCacheEntry::State::Unchecked)
    {
      UnusedParamTargets targets;
      if(collect_unused_param_targets(param, dl, definitions, targets))
      {
        entry.state = UnusedParamCacheEntry::State::Unused;
        entry.targets = std::move(targets);
      }
      else
      {
        entry.state = UnusedParamCacheEntry::State::Used;
      }
    }
    if(entry.state != UnusedParamCacheEntry::State::Unused)
      return std::nullopt;
    meaningless_unused.push_back({i, poisoned});
  }
  return meaningless_unused;
}

enum class RedirectResult
{
  None,
  NonAllocating,
  Allocating
};

inline bool is_unique_cross_module_def(const llvm::Function* fn,
  const CrossModuleContext* ctx)
{
  return ctx != nullptr && !fn->hasLocalLinkage() && !fn->getName().empty() &&
    ctx->definitions.lookup_unique(fn->getName()) == fn;
}

template<typename Fn>
inline void for_each_matching_decl(const llvm::Function* def,
  const CrossModuleContext* ctx, Fn&& cb)
{
  if(!is_unique_cross_module_def(def, ctx))
    return;
  auto it = ctx->decls_by_name.find(def->getName());
  if(it == ctx->decls_by_name.end())
    return;
  for(llvm::Function* decl : it->second)
  {
    if(is_matching_decl(decl, def))
      cb(*decl);
  }
}

inline bool can_resolve_ordinary_in_module(llvm::Module* caller_mod,
  llvm::Function* ordinary, const CrossModuleContext* ctx)
{
  if(caller_mod == ordinary->getParent())
    return true;
  if(!is_unique_cross_module_def(ordinary, ctx))
    return false;
  llvm::GlobalValue* existing_gv =
    caller_mod->getNamedValue(ordinary->getName());
  if(existing_gv == nullptr)
    return true;
  auto* existing = llvm::dyn_cast<llvm::Function>(existing_gv);
  return existing != nullptr && is_matching_decl(existing, ordinary);
}

inline llvm::Function* resolve_ordinary_in_module(llvm::Module* caller_mod,
  llvm::Function* ordinary, CrossModuleContext* ctx)
{
  if(caller_mod == ordinary->getParent())
    return ordinary;
  if(llvm::GlobalValue* existing_gv =
    caller_mod->getNamedValue(ordinary->getName()))
    return llvm::cast<llvm::Function>(existing_gv);
  llvm::Function* decl = llvm::Function::Create(ordinary->getFunctionType(),
    llvm::GlobalValue::ExternalLinkage, ordinary->getAddressSpace(),
    ordinary->getName(), caller_mod);
  decl->setCallingConv(ordinary->getCallingConv());
  decl->setVisibility(ordinary->getVisibility());
  decl->setAttributes(ordinary->getAttributes());
  decl->removeFnAttr(PONY_ATTR_GENERATED);
  ctx->decls_by_name[ordinary->getName()].push_back(decl);
  return decl;
}

// Erases dead instructions, starting from `value_worklist`: GC frame records,
// root borrows, trivially dead instructions, and write-only allocas that do not
// escape. Adds to `dead_fns` and `dead_const_globals` the local functions and
// constant globals that the erased instructions referred to. Returns whether it
// erased anything.
inline bool erase_dead_gc_values(
  llvm::SmallVectorImpl<llvm::WeakTrackingVH>& value_worklist,
  llvm::SmallVectorImpl<llvm::WeakTrackingVH>& dead_fns,
  llvm::SmallVectorImpl<llvm::WeakTrackingVH>& dead_const_globals)
{
  bool changed = false;
  llvm::SmallVector<llvm::WeakTrackingVH, 8> alloca_worklist;
  llvm::SmallPtrSet<const llvm::AllocaInst*, 16> rejected_allocas;

  while(!value_worklist.empty() || !alloca_worklist.empty())
  {
    while(!value_worklist.empty())
    {
      llvm::Value* v = value_worklist.pop_back_val();
      auto* inst = llvm::dyn_cast_or_null<llvm::Instruction>(v);
      if(inst == nullptr || inst->getFunction()->hasOptNone())
        continue;
      if(auto* alloca = llvm::dyn_cast<llvm::AllocaInst>(inst))
      {
        alloca_worklist.push_back(alloca);
        continue;
      }
      if(!inst->use_empty())
      {
        if(is_pointer_derivation(inst))
          collect_underlying_allocas(inst, alloca_worklist);
        continue;
      }
      bool erase = false;
      if(auto* call = llvm::dyn_cast<llvm::CallInst>(inst))
        erase = is_gc_record(*call) || is_gc_root_borrow(*call);
      if(!erase)
        erase = llvm::isInstructionTriviallyDead(inst);
      if(!erase)
        continue;
      for(llvm::Value* op : inst->operands())
      {
        if(llvm::isa<llvm::Instruction>(op))
          value_worklist.push_back(op);
        else if(auto* c = llvm::dyn_cast<llvm::Constant>(op))
          collect_constant_refs(c, dead_fns, dead_const_globals);
      }
      inst->eraseFromParent();
      rejected_allocas.clear();
      changed = true;
    }

    while(!alloca_worklist.empty())
    {
      llvm::Value* v = alloca_worklist.pop_back_val();
      auto* alloca = llvm::dyn_cast_or_null<llvm::AllocaInst>(v);
      if(alloca == nullptr || alloca->getFunction()->hasOptNone() ||
        rejected_allocas.contains(alloca))
        continue;
      if(try_erase_write_only_allocas(alloca, value_worklist, dead_fns,
        dead_const_globals))
      {
        rejected_allocas.clear();
        changed = true;
        break;
      }
      rejected_allocas.insert(alloca);
    }
  }

  return changed;
}

// Adds the GC frame record `record` to `value_worklist`, with the values that
// only forward it.
inline void seed_gc_record(llvm::CallInst* record,
  llvm::SmallVectorImpl<llvm::WeakTrackingVH>& value_worklist)
{
  value_worklist.push_back(record);
  if(!record->use_empty())
    seed_dead_forwarding_leaves(record, value_worklist);
}

} // namespace detail

// Erases the dead GC frame records of `function`, its unused root borrows, and
// the instructions that only they use. Leaves the functions and globals that
// they referred to.
inline bool remove_dead_gc_frames(llvm::Function& function)
{
  llvm::SmallVector<llvm::WeakTrackingVH, 16> value_worklist;
  for(llvm::Instruction& inst : llvm::instructions(function))
  {
    auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
    if(call == nullptr)
      continue;
    if(is_gc_record(*call))
    {
      detail::seed_gc_record(call, value_worklist);
    }
    else if(is_gc_root_borrow(*call))
    {
      // Not every record goes through a GC frame record call (add_frame_record
      // in src/libponyc/codegen/gengc.c). The borrows in it lead to its slot.
      if(call->use_empty())
        value_worklist.push_back(call);
      for(llvm::User* user : call->users())
      {
        auto* store = llvm::dyn_cast<llvm::StoreInst>(user);
        auto* slot = store == nullptr ? nullptr :
          llvm::dyn_cast<llvm::Instruction>(store->getPointerOperand());
        if(slot != nullptr)
          detail::collect_underlying_allocas(slot, value_worklist);
      }
    }
  }
  llvm::SmallVector<llvm::WeakTrackingVH, 8> dead_fns;
  llvm::SmallVector<llvm::WeakTrackingVH, 8> dead_const_globals;
  return detail::erase_dead_gc_values(value_worklist, dead_fns,
    dead_const_globals);
}

inline bool cleanup_dead_gc_frames(llvm::Module& module,
  llvm::ArrayRef<llvm::WeakTrackingVH> seeds = {})
{
  llvm::SmallVector<llvm::WeakTrackingVH, 16> value_worklist;
  llvm::SmallVector<llvm::WeakTrackingVH, 8> dead_fns;
  llvm::SmallVector<llvm::WeakTrackingVH, 8> dead_const_globals;

  auto* ptr = llvm::PointerType::getUnqual(module.getContext());
  auto* identity = llvm::InlineAsm::get(
    llvm::FunctionType::get(ptr, {ptr}, false), "", "=r,0", false);
  for(llvm::Use& use : identity->uses())
  {
    auto* call = llvm::dyn_cast<llvm::CallInst>(use.getUser());
    if(call == nullptr || !call->isCallee(&use) ||
      call->getModule() != &module || call->getFunction()->hasOptNone() ||
      !is_gc_record(*call))
      continue;
    detail::seed_gc_record(call, value_worklist);
  }
  for(const llvm::WeakTrackingVH& seed : seeds)
  {
    llvm::Value* v = seed;
    if(auto* c = llvm::dyn_cast_or_null<llvm::Constant>(v))
      detail::collect_constant_refs(c, dead_fns, dead_const_globals);
    else if(v != nullptr)
      value_worklist.push_back(seed);
  }

  bool changed = detail::erase_dead_gc_values(value_worklist, dead_fns,
    dead_const_globals);

  while(!dead_const_globals.empty() || !dead_fns.empty())
  {
    while(!dead_const_globals.empty())
    {
      llvm::Value* v = dead_const_globals.pop_back_val();
      auto* gv = llvm::dyn_cast_or_null<llvm::GlobalVariable>(v);
      if(gv == nullptr)
        continue;
      gv->removeDeadConstantUsers();
      if(gv->hasLocalLinkage() && gv->isConstant() && gv->hasInitializer() &&
        !gv->hasSection() && !gv->hasComdat() && gv->use_empty() &&
        !gv->isUsedByMetadata())
      {
        detail::collect_constant_refs(gv->getInitializer(), dead_fns,
          dead_const_globals);
        gv->eraseFromParent();
        changed = true;
      }
    }

    while(!dead_fns.empty())
    {
      llvm::Value* v = dead_fns.pop_back_val();
      auto* f = llvm::dyn_cast_or_null<llvm::Function>(v);
      if(f == nullptr)
        continue;
      f->removeDeadConstantUsers();
      bool has_blockaddress = llvm::any_of(*f, [](const llvm::BasicBlock& bb) {
        return bb.hasAddressTaken();
      });
      // Omit isUsedByMetadata() here: it returns true when orphaned
      // !pony.gc.frame metadata for a dead gc_trace_frame remains in the
      // LLVMContext. A live gc_trace_frame has an IR use in a live frame store
      // or, after LowerGcMaps, in llvm.compiler.used, so use_empty() is false.
      if(f->hasLocalLinkage() && !f->isDeclaration() && !f->hasSection() &&
        !f->hasComdat() && !has_blockaddress && f->use_empty())
      {
        for(llvm::Instruction& inst : llvm::instructions(*f))
        {
          for(llvm::Value* op : inst.operands())
          {
            if(auto* c = llvm::dyn_cast<llvm::Constant>(op))
              detail::collect_constant_refs(c, dead_fns, dead_const_globals);
          }
        }
        f->eraseFromParent();
        changed = true;
      }
    }
  }

  return changed;
}

// Returns false when `root` cannot allocate or write GC state. Set `early`
// only before link-time inlining (so `!pony.abi` stores cannot be inlined
// runtime writes). Pass `definitions` in multi-module mode, `reject_collecting`
// to treat collecting functions as allocating, and a fresh `allocation_free`
// cache for each incompatible mode or IR mutation.
inline bool can_allocate(llvm::Function* root, bool early,
  llvm::SmallPtrSetImpl<llvm::Function*>& allocation_free,
  const DefinitionTable* definitions = nullptr,
  const llvm::SmallPtrSetImpl<const llvm::Function*>* reject_collecting =
    nullptr)
{
  if(is_allocation_function(root) || !is_exact_known_def(root, definitions) ||
    detail::is_rejected_collecting(root, reject_collecting))
    return true;
  if(allocation_free.contains(root) || is_marked_never_due(root))
    return false;
  llvm::SmallPtrSet<llvm::Function*, 32> seen;
  llvm::SmallVector<llvm::Function*, 16> work{root};
  while(!work.empty())
  {
    llvm::Function* f = work.pop_back_val();
    if(allocation_free.contains(f) || !seen.insert(f).second)
      continue;
    const llvm::DataLayout& dl = f->getParent()->getDataLayout();
    for(llvm::BasicBlock& bb : *f)
    {
      for(llvm::Instruction& inst : bb)
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
        if(call == nullptr)
        {
          if(inst.mayWriteToMemory())
          {
            auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst);
            if(store == nullptr ||
              detail::can_write_gc_state(*f, store->getPointerOperand(), early))
              return true;
          }
          continue;
        }
        llvm::Function* callee = call->getCalledFunction();
        if(callee == nullptr)
          callee = detail::merged_direct_callee(*call, dl);
        if(callee == nullptr)
          return true;
        // ponyint_gc_native_store and ponyint_gc_native_alias can write an
        // actor flag, so they count here. NoAllocCheck
        // (src/libponylto/noalloc_check.cc) skips them because they don't
        // allocate.
        if(detail::is_non_alloc_gc_helper(callee))
          continue;
        if(is_allocation_function(callee))
          return true;
        if(callee->isIntrinsic())
        {
          if(!call->mayWriteToMemory() ||
            llvm::isa<llvm::LifetimeIntrinsic>(call))
            continue;
          auto* intrinsic = llvm::dyn_cast<llvm::MemIntrinsic>(call);
          if(intrinsic == nullptr ||
            detail::can_write_gc_state(*f, intrinsic->getRawDest(), early))
            return true;
          continue;
        }
        if(detail::is_interposable_or_noipa(callee) ||
          detail::is_rejected_collecting(callee, reject_collecting))
          return true;
        if(definitions == nullptr && is_marked_never_due(callee))
          continue;
        if(callee->isDeclaration() ||
          (definitions != nullptr && callee->hasAvailableExternallyLinkage()))
        {
          if(definitions != nullptr)
          {
            llvm::Function* def = definitions->lookup_unique(callee->getName());
            if(def == nullptr || !detail::has_matching_signature(callee, def) ||
              !is_exact_known_def(def, definitions) ||
              is_allocation_function(def) ||
              detail::is_rejected_collecting(def, reject_collecting))
              return true;
            work.push_back(def);
            continue;
          }
          return true;
        }
        if(definitions != nullptr)
        {
          if(!is_exact_known_def(callee, definitions))
            return true;
        }
        else if(!is_exact_known_def(callee, nullptr) &&
          !(callee->hasAvailableExternallyLinkage() &&
            !detail::is_interposable_or_noipa(callee)))
        {
          return true;
        }
        work.push_back(callee);
      }
    }
  }
  allocation_free.insert(seen.begin(), seen.end());
  return false;
}

// Returns false when `root` cannot start or finish a mid-behavior collection.
// Pass `definitions` in multi-module mode (`nullptr` reads
// PONY_ATTR_GC_COLLECT_FREE on declarations) and do not reuse `collection_free`
// across IR mutations that can introduce new callees.
inline bool can_collect(llvm::Function* root,
  llvm::SmallPtrSetImpl<llvm::Function*>& collection_free,
  const DefinitionTable* definitions = nullptr)
{
  if(is_gc_poll(root) || is_gc_collection_end(root) || is_gc_begin_mark(root) ||
    !is_exact_known_def(root, definitions))
    return true;
  if(collection_free.contains(root))
    return false;
  llvm::SmallPtrSet<llvm::Function*, 32> seen;
  llvm::SmallVector<llvm::Function*, 16> work{root};
  while(!work.empty())
  {
    llvm::Function* f = work.pop_back_val();
    if(collection_free.contains(f) || !seen.insert(f).second)
      continue;
    const llvm::DataLayout& dl = f->getParent()->getDataLayout();
    for(llvm::BasicBlock& bb : *f)
    {
      for(llvm::Instruction& inst : bb)
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
        if(call == nullptr || is_gc_record(*call) || is_gc_root_borrow(*call))
          continue;
        llvm::Function* callee = call->getCalledFunction();
        if(callee == nullptr)
          callee = detail::merged_direct_callee(*call, dl);
        if(callee == nullptr)
          return true;
        if(is_gc_poll(callee) || is_gc_collection_end(callee) ||
          is_gc_begin_mark(callee))
          return true;
        if(detail::is_non_alloc_gc_helper(callee))
          continue;
        if(callee->isIntrinsic())
          continue;
        if(detail::is_interposable_or_noipa(callee))
          return true;
        if(callee->isDeclaration() ||
          (definitions != nullptr && callee->hasAvailableExternallyLinkage()))
        {
          if(definitions != nullptr)
          {
            DefinitionTable::Lookup found =
              definitions->classify(callee->getName());
            if(found.state == DefinitionTable::State::Ambiguous)
              return true;
            if(found.state == DefinitionTable::State::Unique)
            {
              llvm::Function* def = found.def;
              if(!detail::has_matching_signature(callee, def) ||
                is_gc_poll(def) || is_gc_collection_end(def) ||
                is_gc_begin_mark(def) || !is_exact_known_def(def, definitions))
                return true;
              work.push_back(def);
              continue;
            }
            if(callee->hasAvailableExternallyLinkage())
              return true;
          }
          // Check only the call-site attribute before PONY_ATTR_GC_COLLECT_FREE
          // because recursive collecting copies carry PONY_ATTR_GC_NEEDS_POLL
          // as a function attribute.
          if(call->getAttributes().hasFnAttr(PONY_ATTR_GC_NEEDS_POLL))
            return true;
          if(callee->hasFnAttribute(PONY_ATTR_GC_COLLECT_FREE))
            continue;
          // Ordinary Pony methods, C/FFI functions, and runtime allocators
          // never start a mid-behavior collection. Cross-package collecting
          // copies carry PONY_ATTR_GC_COLLECTING on their declarations.
          if(callee->hasFnAttribute(PONY_ATTR_GC_COLLECTING) ||
            callee->hasFnAttribute(PONY_ATTR_GC_NEEDS_POLL) ||
            call->getMetadata(PONY_MD_GC_FRAME) != nullptr)
            return true;
          continue;
        }
        if(definitions != nullptr)
        {
          if(!is_exact_known_def(callee, definitions))
            return true;
        }
        else if(!is_exact_known_def(callee, nullptr) &&
          !(callee->hasAvailableExternallyLinkage() &&
            !detail::is_interposable_or_noipa(callee)))
        {
          return true;
        }
        work.push_back(callee);
      }
    }
  }
  collection_free.insert(seen.begin(), seen.end());
  return false;
}

inline void collect_gc_pairs(llvm::Module& module,
  llvm::SmallVectorImpl<std::pair<llvm::Function*, llvm::Function*>>& out,
  llvm::SmallPtrSetImpl<const llvm::Function*>* collecting_fns = nullptr)
{
  for(llvm::GlobalVariable& global : module.globals())
  {
    if(global.getMetadata(PONY_MD_GC_PAIRS) == nullptr ||
      !global.hasInitializer())
      continue;
    auto* pairs = llvm::dyn_cast<llvm::ConstantArray>(global.getInitializer());
    if(pairs == nullptr)
      continue;
    for(unsigned i = 0; i + 1 < pairs->getNumOperands(); i += 2)
    {
      auto* ordinary = llvm::dyn_cast<llvm::Function>(pairs->getOperand(i));
      auto* collecting =
        llvm::dyn_cast<llvm::Function>(pairs->getOperand(i + 1));
      if(ordinary != nullptr && collecting != nullptr)
      {
        out.push_back({ordinary, collecting});
        if(collecting_fns != nullptr)
          collecting_fns->insert(collecting);
      }
    }
  }
}

namespace detail {

inline RedirectResult optimize_gc_pair(llvm::Function& collecting,
  llvm::Function* ordinary, bool early,
  llvm::SmallPtrSetImpl<llvm::Function*>& allocation_free,
  llvm::SmallPtrSetImpl<llvm::Function*>& collection_free,
  llvm::function_ref<void(llvm::Module*, llvm::Value*)> record_seed,
  CrossModuleContext* ctx)
{
  const DefinitionTable* definitions =
    ctx != nullptr ? &ctx->definitions : nullptr;
  if(!is_exact_known_def(ordinary, definitions) ||
    ordinary->arg_size() + 1 != collecting.arg_size() ||
    (ordinary->getReturnType() != collecting.getReturnType() &&
      !collecting.getReturnType()->isVoidTy()) ||
    ordinary->getCallingConv() != collecting.getCallingConv())
    return RedirectResult::None;
  bool same_params = true;
  for(llvm::Argument& param : ordinary->args())
    same_params &= param.getType() ==
      collecting.getArg(param.getArgNo())->getType();
  if(!same_params || !is_exact_known_def(&collecting, definitions) ||
    !collecting.getArg(ordinary->arg_size())->getType()->isPointerTy())
    return RedirectResult::None;

  // Read PONY_ATTR_GC_NEEDS_POLL from the call's own attributes.
  // CallBase::hasFnAttr also reads the called function's attributes, and
  // every recursive copy carries it. Pre-scan before walking call graphs so
  // dead, inlined, and already redirected pairs return immediately across
  // fixpoint rounds.
  llvm::SmallVector<llvm::CallInst*, 8> candidates;
  auto collect_candidates = [&](llvm::Function& target, bool cross_module) {
    for(llvm::Use& use : target.uses())
    {
      auto* call = llvm::dyn_cast<llvm::CallInst>(use.getUser());
      if(call == nullptr || !call->isCallee(&use) ||
        call->getCalledFunction() != &target || call->hasOperandBundles() ||
        call->isMustTailCall() ||
        call->getAttributes().hasFnAttr(PONY_ATTR_GC_NEEDS_POLL))
        continue;
      if(cross_module && call->getCallingConv() != collecting.getCallingConv())
        continue;
      if(!can_resolve_ordinary_in_module(call->getModule(), ordinary, ctx))
        continue;
      candidates.push_back(call);
    }
  };
  collect_candidates(collecting, false);
  for_each_matching_decl(&collecting, ctx,
    [&](llvm::Function& decl) { collect_candidates(decl, true); });
  if(candidates.empty())
    return RedirectResult::None;

  // Before link-time inlining, a copy that can't collect allocates what the
  // ordinary method allocates, so the call can go to the ordinary method even
  // if that allocates. Later that isn't true. HeapToStack can remove an
  // allocation from the copy and not from the ordinary method. If
  // RemoveIdlePolls then removed the polls of the copy, or of a copy that it
  // calls or that was inlined into it, nothing would poll for the allocation
  // that is left.
  bool ordinary_can_allocate = can_allocate(ordinary, early, allocation_free,
    definitions);
  if(ordinary_can_allocate &&
    (!early || can_collect(&collecting, collection_free, definitions)))
    return RedirectResult::None;

  const llvm::DataLayout& dl = ordinary->getParent()->getDataLayout();
  llvm::SmallVector<llvm::CallInst*, 8> calls;
  // strip marks each parameter the ordinary method doesn't read that some
  // redirected call gives a meaningless argument. poisoned marks each parameter
  // that some redirected call passes poison or undef for.
  llvm::SmallVector<bool, 8> strip(ordinary->arg_size(), false);
  llvm::SmallVector<bool, 8> poisoned(ordinary->arg_size(), false);
  llvm::SmallVector<UnusedParamCacheEntry, 8> cached_unused(
    ordinary->arg_size());
  for(llvm::CallInst* call : candidates)
  {
    auto meaningless_unused = attributes_to_drop_on_redirect(*call, collecting,
      *ordinary, dl, definitions, cached_unused);
    if(!meaningless_unused.has_value())
      continue;
    for(const MeaninglessArgument& argument : *meaningless_unused)
    {
      strip[argument.index] = true;
      if(argument.poisoned)
        poisoned[argument.index] = true;
    }
    calls.push_back(call);
  }

  static const llvm::AttributeMask ub_implying =
    llvm::AttributeFuncs::getUBImplyingAttributes();
  for(llvm::Argument& param : ordinary->args())
  {
    unsigned i = param.getArgNo();
    if(!strip[i])
      continue;
    assert(cached_unused[i].state == UnusedParamCacheEntry::State::Unused);
    // Remove the attributes that make a meaningless argument undefined
    // behavior, once, before redirecting any call, across the ordinary method
    // and any forwarding thunk chain it calls. Nothing in that chain reads the
    // parameter, so removing the attributes can't change what those functions
    // do for other callers. Point debug records that refer to a parameter in
    // poisoned at poison, as dead-argument elimination does: a redirected
    // call's argument there has no defined value. When the calls pass only
    // real values the copy ignores, leave the debug records alone, because
    // those values are still the arguments.
    for(const auto& [fn, idx] : cached_unused[i].targets.params)
    {
      unsigned param_idx = idx;
      fn->removeParamAttrs(param_idx, ub_implying);
      for_each_matching_decl(fn, ctx,
        [&](llvm::Function& decl) {
          decl.removeParamAttrs(param_idx, ub_implying);
        });
    }
    for(auto [fwd_call, arg_no] : cached_unused[i].targets.call_args)
      fwd_call->removeParamAttrs(arg_no, ub_implying);
    if(poisoned[i])
    {
      for(llvm::Value* v : cached_unused[i].targets.metadata_values)
      {
        if(v->isUsedByMetadata())
          llvm::ValueAsMetadata::handleRAUW(v,
            llvm::PoisonValue::get(v->getType()));
      }
    }
  }

  for(llvm::CallInst* call : calls)
  {
    llvm::Module* caller_mod = call->getModule();
    llvm::Function* target =
      resolve_ordinary_in_module(caller_mod, ordinary, ctx);
    llvm::Value* parent_arg = call->getArgOperand(ordinary->arg_size());
    if(llvm::isa<llvm::Instruction>(parent_arg) ||
      llvm::isa<llvm::Constant>(parent_arg))
      record_seed(caller_mod, parent_arg);
    llvm::SmallVector<llvm::Value*, 8> args;
    for(llvm::Argument& param : ordinary->args())
      args.push_back(call->getArgOperand(param.getArgNo()));
    llvm::IRBuilder<> builder(call);
    builder.SetCurrentDebugLocation(call->getDebugLoc());
    llvm::CallInst* replacement = builder.CreateCall(target, args);
    replacement->setCallingConv(ordinary->getCallingConv());
    // A collecting copy of a method that returns `None` returns nothing.
    if(!call->getType()->isVoidTy())
      call->replaceAllUsesWith(replacement);
    call->eraseFromParent();
  }
  if(calls.empty())
    return RedirectResult::None;
  return ordinary_can_allocate ? RedirectResult::Allocating :
    RedirectResult::NonAllocating;
}

} // namespace detail

// Iterates `pairs` to a fixpoint, redirecting eligible collecting-copy calls
// to their ordinary methods and reporting dead-frame seeds via `record_seed`.
// Pass `ctx` in multi-module mode; `nullptr` redirects within one module.
inline bool optimize_gc_pairs(
  llvm::ArrayRef<std::pair<llvm::Function*, llvm::Function*>> pairs, bool early,
  llvm::function_ref<void(llvm::Module*, llvm::Value*)> record_seed,
  CrossModuleContext* ctx = nullptr)
{
  llvm::SmallPtrSet<llvm::Function*, 32> allocation_free;
  llvm::SmallPtrSet<llvm::Function*, 32> collection_free;
  bool changed = false;
  bool round_changed;
  do
  {
    round_changed = false;
    for(auto [ordinary, collecting] : pairs)
    {
      detail::RedirectResult result = detail::optimize_gc_pair(*collecting,
        ordinary, early, allocation_free, collection_free, record_seed, ctx);
      if(result != detail::RedirectResult::None)
      {
        round_changed = true;
        changed = true;
        collection_free.clear();
        if(result == detail::RedirectResult::Allocating)
          allocation_free.clear();
      }
    }
  } while(round_changed);
  return changed;
}

} // namespace gc_redirect
} // namespace pony

#endif
