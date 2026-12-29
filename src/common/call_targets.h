#ifndef PONY_COMMON_CALL_TARGETS_H
#define PONY_COMMON_CALL_TARGETS_H

#include <llvm/ADT/STLExtras.h>
#include <llvm/IR/DataLayout.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/InstrTypes.h>

namespace pony {

inline bool type_contains_pointer(const llvm::Type* type)
{
  if(type->isPointerTy())
    return true;

  if(const auto* vec = llvm::dyn_cast<llvm::VectorType>(type))
    return vec->getElementType()->isPointerTy();

  if(const auto* arr = llvm::dyn_cast<llvm::ArrayType>(type))
    return type_contains_pointer(arr->getElementType());

  if(const auto* st = llvm::dyn_cast<llvm::StructType>(type))
    return llvm::any_of(st->elements(), type_contains_pointer);

  return false;
}

// Whether LLVM can take a value of one type for a value of the other when it
// merges functions. It compares the elements of structs, which are our tuples.
inline bool same_representation(llvm::Type* a, llvm::Type* b,
  const llvm::DataLayout& layout)
{
  auto* a_struct = llvm::dyn_cast<llvm::StructType>(a);
  auto* b_struct = llvm::dyn_cast<llvm::StructType>(b);

  if((a_struct == nullptr) || (b_struct == nullptr))
    return llvm::CastInst::isBitOrNoopPointerCastable(a, b, layout);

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
inline bool can_be_target(llvm::FunctionType* call, llvm::FunctionType* target,
  const llvm::DataLayout& layout)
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

} // namespace pony

#endif
