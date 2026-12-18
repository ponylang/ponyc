#ifndef TEST_LIBPONYC_TRACE_HOLDER_UTIL_H
#define TEST_LIBPONYC_TRACE_HOLDER_UTIL_H

#include <vector>
#include <gtest/gtest.h>
#include <codegen/gentrace.h>
#include "llvm_config_begin.h"
#include <llvm/IR/Function.h>
#include <llvm/IR/InstrTypes.h>
#include <llvm/IR/Module.h>
#include "llvm_config_end.h"

inline bool is_holder_trace(const llvm::Function* fn)
{
  return (fn != nullptr) &&
    (fn->getName().find(GENTRACE_HOLDER_NAME) != llvm::StringRef::npos);
}

// The holder trace functions that fn calls, each once, in the order fn first
// calls them. They're defined in the first module, so fn has to be there too:
// a call to one that fn's module only declares fails the test.
inline std::vector<llvm::Function*> holder_traces_called(llvm::Function* fn)
{
  std::vector<llvm::Function*> found;

  for(auto& bb : *fn)
  {
    for(auto& inst : bb)
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if((call == nullptr) || !is_holder_trace(call->getCalledFunction()))
        continue;

      llvm::Function* def = fn->getParent()->getFunction(
        call->getCalledFunction()->getName());

      if((def == nullptr) || def->isDeclaration())
      {
        ADD_FAILURE() << fn->getName().str() << " calls "
          << call->getCalledFunction()->getName().str()
          << ", which its module doesn't define";
        continue;
      }

      bool seen = false;

      for(auto* f : found)
        seen = seen || (f == def);

      if(!seen)
        found.push_back(def);
    }
  }

  return found;
}

// fn, then the holder trace functions it calls: the functions that hold the
// trace code for the values fn traces.
inline std::vector<llvm::Function*> with_holder_traces(llvm::Function* fn)
{
  std::vector<llvm::Function*> fns{fn};

  for(auto* h : holder_traces_called(fn))
    fns.push_back(h);

  return fns;
}

// The blocks of fn and of the holder trace functions it calls.
inline std::vector<llvm::BasicBlock*> trace_blocks(llvm::Function* fn)
{
  std::vector<llvm::BasicBlock*> blocks;

  for(auto* f : with_holder_traces(fn))
  {
    for(auto& bb : *f)
      blocks.push_back(&bb);
  }

  return blocks;
}

#endif
