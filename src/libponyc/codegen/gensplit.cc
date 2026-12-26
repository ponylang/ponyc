#include "gensplit.h"
#include "genopt.h"
#include "../ast/error.h"
#include "../ast/stringtab.h"
#include "../pkg/package.h"

#include "llvm_config_begin.h"

#include <llvm/ADT/MapVector.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/ADT/StringMap.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/InstrTypes.h>
#include <llvm/IR/Module.h>
#include <llvm/Analysis/ModuleSummaryAnalysis.h>
#include <llvm/Analysis/ProfileSummaryInfo.h>
#include <llvm/Bitcode/BitcodeWriter.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Transforms/Utils/AssignGUID.h>
#include <llvm/Transforms/Utils/ModuleUtils.h>

#include "../../common/call_targets.h"

#include "llvm_config_end.h"

#include "../../libponyrt/mem/pool.h"
#include "../../common/create_file.h"
#include "../../common/lto_attributes.h"
#include "../../common/lto_metadata.h"
#include "ponyassert.h"

#include <errno.h>
#include <string.h>

#ifdef PLATFORM_IS_WINDOWS
#  include <io.h>
#  define unlink_file _unlink
#else
#  include <unistd.h>
#  define unlink_file unlink
#endif

using namespace llvm;

typedef SmallPtrSet<Function*, 16> function_set_t;

// The tables that mark_virtual_call in gencall.c made for a module, by name.
typedef StringMap<GlobalVariable*> target_tables_t;

// What NoAllocCheck looks into when it checks one module.
struct NoAllocModule
{
  target_tables_t tables;
  function_set_t seen;
  SmallPtrSet<FunctionType*, 8> types;

  // The functions left to look at, each with a \noalloc\ method that can reach
  // it.
  SmallVector<std::pair<Function*, Function*>, 16> work;

  void add(Function* f, Function* root)
  {
    if(f->hasFnAttribute(PONY_ATTR_GENERATED) &&
      !f->hasFnAttribute(PONY_ATTR_NEEDS_FFI) && seen.insert(f).second)
      work.push_back({f, root});
  }
};

// Prepares the modules for a ThinLTO link, which checks each of them by itself,
// and returns the functions that need an import. The check of a \noalloc\
// method needs the body of every function that the method can reach through
// direct calls. A function that it can run through a vtable gets
// PONY_ATTR_VIRTUAL_TARGET, and its own module checks it.
//
// This looks at the calls before the link. If the link can remove a virtual
// call, or find out which of the functions it runs, all of them are still
// checked (#8988).
static function_set_t prepare_noalloc_modules(compile_t* c)
{
  StringMap<Function*> definitions;
  SmallVector<Function*, 16> noalloc_functions;
  MapVector<Module*, NoAllocModule> modules;

  for(size_t i = 0; i < c->per_module_count; i++)
  {
    Module& mod = *unwrap(c->per_module_states[i].module);
    NoAllocModule& state = modules[&mod];

    for(GlobalVariable& global : mod.globals())
    {
      if(MDNode* node = global.getMetadata(PONY_MD_VIRTUAL_TARGETS))
        state.tables[cast<MDString>(node->getOperand(0))->getString()] =
          &global;
    }

    for(Function& f : mod)
    {
      if(f.isDeclaration() || !f.hasFnAttribute(PONY_ATTR_GENERATED))
        continue;

      if(f.hasFnAttribute(PONY_ATTR_NOALLOC))
      {
        noalloc_functions.push_back(&f);
        state.add(&f, &f);
      }

      if(!f.hasLocalLinkage())
        definitions[f.getName()] = &f;
    }
  }

  function_set_t imports;
  SmallPtrSet<CallBase*, 16> virtual_calls;

  auto look_at = [&](Module* mod, NoAllocModule& state, Function* f,
    Function* root)
  {
    for(Instruction& inst : instructions(*f))
    {
      auto* call = dyn_cast<CallBase>(&inst);

      if(call == nullptr)
        continue;

      auto* callee = dyn_cast<Function>(call->getCalledOperand());

      if((callee != nullptr) && callee->isDeclaration())
        callee = definitions.lookup(callee->getName());

      if(callee != nullptr)
      {
        // A \noalloc\ function is checked in its own module. If it's inlined
        // here, what it calls is checked here too.
        if((callee->getParent() != mod) &&
          callee->hasFnAttribute(PONY_ATTR_GENERATED) &&
          !callee->hasFnAttribute(PONY_ATTR_NOALLOC))
          imports.insert(callee);

        state.add(callee, root);
        continue;
      }

      // LTO can find out what this call runs, and inline it here. Each
      // function that it can run has the attribute too, has
      // PONY_ATTR_NEEDS_FFI, only traps, or is one that codegen made for
      // `is` or `digestof`, none of which needs an import.
      if(call->isIndirectCall() && call->hasFnAttr(PONY_ATTR_NOALLOC) &&
        state.types.insert(call->getFunctionType()).second)
      {
        for(Function* target : noalloc_functions)
        {
          if(pony::can_be_target(call->getFunctionType(),
            target->getFunctionType(), mod->getDataLayout()))
            state.add(target, root);
        }
      }

      if(!call->hasFnAttr(PONY_ATTR_VIRTUAL_CALL))
        continue;

      GlobalVariable* table = modules[f->getParent()].tables.lookup(
        call->getFnAttr(PONY_ATTR_VIRTUAL_CALL).getValueAsString());
      pony_assert(table != nullptr);
      virtual_calls.insert(call);

      MDNode* names = table->getMetadata(PONY_MD_VIRTUAL_TARGETS);

      for(Use& use : table->getInitializer()->operands())
      {
        auto* target = cast<Function>(use.get());

        if(target->isDeclaration())
          target = definitions.lookup(target->getName());

        pony_assert(target != nullptr);

        if(!target->hasFnAttribute(PONY_ATTR_VIRTUAL_TARGET))
        {
          auto* name = cast<MDString>(
            names->getOperand(use.getOperandNo() + 1));
          target->addFnAttr(PONY_ATTR_VIRTUAL_TARGET,
            (root->getName() + " " + name->getString()).str());
        }

        modules[target->getParent()].add(target, root);

        // LTO can inline this one here too.
        state.add(target, root);
      }
    }
  };

  // A module can add a function to another one.
  for(bool changed = true; changed;)
  {
    changed = false;

    for(auto& entry : modules)
    {
      while(!entry.second.work.empty())
      {
        auto item = entry.second.work.pop_back_val();
        look_at(entry.first, entry.second, item.first, item.second);
        changed = true;
      }
    }
  }

  // Every function that one of these calls can run has a check of its own now.
  for(CallBase* call : virtual_calls)
  {
    call->removeFnAttr(PONY_ATTR_VIRTUAL_CALL);
    call->addFnAttr(Attribute::get(call->getContext(), PONY_ATTR_NOALLOC));
  }

  for(auto& entry : modules)
  {
    SmallPtrSet<Constant*, 8> tables;

    for(auto& table : entry.second.tables)
      tables.insert(table.second);

    removeFromUsedLists(*entry.first, [&](Constant* value) {
      return tables.contains(value);
    });

    for(auto& table : entry.second.tables)
      table.second->eraseFromParent();
  }

  return imports;
}

// Builds the summary that a ThinLTO link uses to decide what to import. A
// function in `imports` gets imported even if it's big or \noinline\.
static ModuleSummaryIndex build_summary(Module& mod,
  const function_set_t& imports)
{
  SmallVector<std::pair<Function*, AttributeList>, 16> changed;

  for(Function& f : mod)
  {
    if(!imports.contains(&f))
      continue;

    changed.push_back({&f, f.getAttributes()});
    f.removeFnAttr(Attribute::NoInline);
    f.addFnAttr(Attribute::AlwaysInline);
  }

  ProfileSummaryInfo PSI(mod);
  ModuleSummaryIndex index = buildModuleSummaryIndex(
    mod,
    /*GetBFICallback=*/nullptr,
    &PSI);

  // Only the summary says so. The functions keep their own attributes.
  for(auto& entry : changed)
    entry.first->setAttributes(entry.second);

  return index;
}

static bool write_module_bitcode(compile_t* c, Module& mod,
  const function_set_t& imports, const char* file_bc, errors_t* errors)
{
  if(c->opt->verbosity >= VERBOSITY_MINIMAL)
    fprintf(stderr, "Writing %s\n", file_bc);

  int fd = ponyint_create_file_fd(file_bc, 0666, PONY_CREATE_BINARY);

  if(fd == -1)
  {
    errorf(errors, NULL, "couldn't write bitcode to %s: %s",
      file_bc, strerror(errno));
    return false;
  }

  raw_fd_ostream out(fd, /*shouldClose=*/true);

  if(c->opt->fat_lto)
  {
    WriteBitcodeToFile(mod, out);
  }
  else
  {
    AssignGUIDPass::runOnModule(mod);

    ModuleSummaryIndex index = build_summary(mod, imports);

    WriteBitcodeToFile(mod, out,
      /*ShouldPreserveUseListOrder=*/false,
      &index,
      /*GenerateHash=*/true);
  }

  // Close before clearing the error. A failed close is then reported, and the
  // destructor has no error left to treat as fatal.
  out.close();

  if(out.has_error())
  {
    std::string reason = out.error().message();
    out.clear_error();
    errorf(errors, NULL, "error writing bitcode to %s: %s", file_bc,
      reason.c_str());
    unlink_file(file_bc);
    return false;
  }

  return true;
}

void gensplit_name_local_values(LLVMModuleRef module, size_t index)
{
  Module& mod = *unwrap(module);
  unsigned anon_id = 0;

  for(auto& G : mod.global_values())
  {
    if(!G.hasName() && G.hasLocalLinkage())
    {
      char name[128];
      snprintf(name, sizeof(name), "__pony_priv.%zu.%u", index, anon_id++);
      G.setName(name);
    }
  }
}

static bool emit_per_module_bitcode(compile_t* c, const char*** out_files,
  size_t* out_count)
{
  errors_t* errors = c->opt->check.errors;
  size_t count = c->per_module_count;

  if(c->opt->verbosity >= VERBOSITY_MINIMAL)
    fprintf(stderr, "Emitting %zu per-module LLVM modules\n", count);

  const char** files = (const char**)ponyint_pool_alloc_size(
    count * sizeof(const char*));

  function_set_t imports;

  if(!c->opt->fat_lto && c->has_noalloc)
    imports = prepare_noalloc_modules(c);

  for(size_t i = 0; i < count; i++)
  {
    char suffix[256];
    const char* mod_sym = c->per_module_states[i].module_symbol;
    const char* suffix_name;
    if(mod_sym != NULL)
      suffix_name = mod_sym;
    else if(i == 0)
      suffix_name = "main";
    else
      suffix_name = module_filename(c->per_module_states[i].pony_module);
    snprintf(suffix, sizeof(suffix), ".%s.bc", suffix_name);
    const char* file_bc = suffix_filename(c, c->opt->output, "",
      c->filename, suffix);

    Module& mod = *unwrap(c->per_module_states[i].module);
    mod.setSourceFileName(file_bc);

    gensplit_name_local_values(c->per_module_states[i].module, i);

    if(!write_module_bitcode(c, mod, imports, file_bc, errors))
    {
      for(size_t j = 0; j < i; j++)
        unlink_file(files[j]);

      ponyint_pool_free_size(count * sizeof(const char*), files);
      return false;
    }

    files[i] = file_bc;
  }

  *out_files = files;
  *out_count = count;
  return true;
}

bool split_and_emit_bitcode(compile_t* c, const char*** out_files,
  size_t* out_count)
{
  return emit_per_module_bitcode(c, out_files, out_count);
}

void cleanup_bc_files(const char** files, size_t count)
{
  for(size_t i = 0; i < count; i++)
    unlink_file(files[i]);

  ponyint_pool_free_size(count * sizeof(const char*), (void*)files);
}
