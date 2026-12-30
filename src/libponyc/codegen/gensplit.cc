#include "gensplit.h"
#include "genopt.h"
#include "../ast/error.h"
#include "../ast/stringtab.h"
#include "../pkg/package.h"

#include "llvm_config_begin.h"

#include <llvm/ADT/DenseSet.h>
#include <llvm/ADT/MapVector.h>
#include <llvm/ADT/SetVector.h>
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
#include "../../common/gc_call_redirect.h"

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

struct NoAllocPrep
{
  function_set_t imports;
  DenseMap<Function*, SmallSetVector<Function*, 8>> virtual_edges;
};

// The tables that mark_virtual_call in gencall.c made for a module, by name.
typedef StringMap<GlobalVariable*> target_tables_t;

// What NoAllocCheck looks into when it checks one module.
struct NoAllocModule
{
  target_tables_t tables;
  target_tables_t noalloc_tables;
  // The table that keep_target_names in genopt.cc made.
  GlobalVariable* target_names = nullptr;
  function_set_t seen;
  // The functions that make an indirect call with PONY_ATTR_NOALLOC, by the
  // type of the call.
  DenseMap<FunctionType*, SmallSetVector<Function*, 4>> noalloc_callers;

  // The functions left to look at.
  SmallVector<Function*, 16> work;

  void add(Function* f)
  {
    if(f->hasFnAttribute(PONY_ATTR_GENERATED) &&
      !f->hasFnAttribute(PONY_ATTR_NEEDS_FFI) && seen.insert(f).second)
      work.push_back(f);
  }
};

// Prepares the modules for a ThinLTO link, which checks each of them by itself,
// and returns the functions that need an import along with virtual-call edges
// for module summaries. The check of a \noalloc\ method needs the body of every
// function that the method can reach through direct calls or virtual calls
// devirtualized during LTO. A non-\noalloc\ function that it can run through a
// vtable gets PONY_ATTR_VIRTUAL_TARGET, and its own module checks it.
// ThinLTO imports \noalloc\ virtual targets through
// PONY_MD_NOALLOC_VIRTUAL_TARGETS without adding PONY_ATTR_VIRTUAL_TARGET
// or PONY_MD_CALL_TARGETS entries.
//
// If nothing that such a call can run has anything to find even now, the call
// gets PONY_ATTR_NOALLOC. Otherwise LTO can still remove the call or the
// allocation, or find out which function the call runs. So the call gets
// PONY_ATTR_RECORDED_CALL, and the result of the check of such a function only
// matters if noalloc_errors in src/libponylto/noalloc_records.h finds that a
// call that is left after LTO can run it.
static NoAllocPrep prepare_noalloc_modules(compile_t* c)
{
  StringMap<Function*> definitions;
  // The functions that the vtables have now, by the name that the tables of
  // virtual targets have for the original.
  StringMap<SmallVector<Function*, 2>> in_vtables;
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

      if(MDNode* node = global.getMetadata(PONY_MD_NOALLOC_VIRTUAL_TARGETS))
        state.noalloc_tables[cast<MDString>(node->getOperand(0))->getString()] =
          &global;

      if(MDNode* node = global.getMetadata(PONY_MD_TARGET_NAMES))
      {
        state.target_names = &global;

        for(Use& use : global.getInitializer()->operands())
          in_vtables[cast<MDString>(node->getOperand(use.getOperandNo()))
            ->getString()].push_back(cast<Function>(use.get()));
      }
    }

    for(Function& f : mod)
    {
      if(f.isDeclaration() || !f.hasFnAttribute(PONY_ATTR_GENERATED))
        continue;

      if(f.hasFnAttribute(PONY_ATTR_NOALLOC))
      {
        noalloc_functions.push_back(&f);
        state.add(&f);
      }

      if(!f.hasLocalLinkage())
        definitions[f.getName()] = &f;
    }
  }

  NoAllocPrep prep;
  SmallPtrSet<CallBase*, 16> virtual_calls;
  // The functions that can have something to find, themselves or in what they
  // call, and the callers of each function.
  SmallSetVector<Function*, 16> suspects;
  DenseMap<Function*, SmallSetVector<Function*, 4>> callers;
  // The indirect calls that can run each \noalloc\ function, as keys of
  // noalloc_callers.
  DenseMap<Function*, SmallVector<std::pair<Module*, FunctionType*>, 4>>
    noalloc_calls;

  // The functions that name number `i` in a table stands for: the one that
  // codegen gave the name, and what the vtables of its module have for it. That
  // can be an equal function that LLVM put there, or one that unboxes the
  // receiver and calls the first one.
  auto targets_for = [&](GlobalVariable* table, unsigned i,
    const char* md_kind)
  {
    MDNode* node = table->getMetadata(md_kind);
    StringRef name = cast<MDString>(node->getOperand(i + 1))->getString();
    SmallSetVector<Function*, 2> targets;

    if(Function* target = definitions.lookup(name))
      targets.insert(target);

    auto it = in_vtables.find(name);

    if(it != in_vtables.end())
      targets.insert(it->second.begin(), it->second.end());

    pony_assert(!targets.empty());
    return targets;
  };

  auto is_scalar_only_noinline_noalloc = [](const Function* callee,
    const Module* mod) -> bool
  {
    return (callee->getParent() != mod) &&
      callee->hasFnAttribute(PONY_ATTR_NOALLOC) &&
      callee->hasFnAttribute(Attribute::NoInline) &&
      none_of(callee->args(), [](const Argument& a) {
        return pony::type_contains_pointer(a.getType());
      });
  };

  auto look_at = [&](Module* mod, NoAllocModule& state, Function* f)
  {
    for(Instruction& inst : instructions(*f))
    {
      auto* call = dyn_cast<CallBase>(&inst);

      if(call == nullptr)
        continue;

      auto* callee = dyn_cast<Function>(call->getCalledOperand());

      if((callee != nullptr) && callee->isDeclaration())
      {
        if(Function* definition = definitions.lookup(callee->getName()))
          callee = definition;
      }

      if(callee != nullptr)
      {
        bool scalar_only_noinline_noalloc =
          is_scalar_only_noinline_noalloc(callee, mod);

        // Import cross-module generated callees, including
        // \noinline\ \noalloc\ ones with pointer-containing parameters so
        // ThinLTO has their bodies for FunctionAttrs and HeapToStack.
        if((callee->getParent() != mod) &&
          callee->hasFnAttribute(PONY_ATTR_GENERATED) &&
          !callee->hasFnAttribute(PONY_ATTR_NEEDS_FFI) &&
          !scalar_only_noinline_noalloc)
          prep.imports.insert(callee);

        if(!callee->hasFnAttribute(PONY_ATTR_NEEDS_FFI) &&
          !call->hasFnAttr(PONY_ATTR_NEEDS_FFI))
        {
          if(callee->hasFnAttribute(PONY_ATTR_GENERATED) &&
            !callee->isDeclaration())
            callers[callee].insert(f);
          else if(!callee->isIntrinsic())
            suspects.insert(f);
        }

        if(!scalar_only_noinline_noalloc)
          state.add(callee);
        continue;
      }

      if(!call->hasFnAttr(PONY_ATTR_NOALLOC) &&
        !call->hasFnAttr(PONY_ATTR_VIRTUAL_CALL))
        suspects.insert(f);

      bool has_noalloc_virtual =
        call->hasFnAttr(PONY_ATTR_NOALLOC_VIRTUAL_CALL);
      bool has_virtual = call->hasFnAttr(PONY_ATTR_VIRTUAL_CALL);

      if(has_noalloc_virtual || has_virtual)
      {
        StringRef name = has_noalloc_virtual ?
          call->getFnAttr(PONY_ATTR_NOALLOC_VIRTUAL_CALL).getValueAsString() :
          call->getFnAttr(PONY_ATTR_VIRTUAL_CALL).getValueAsString();

        if(GlobalVariable* noalloc_table =
          modules[f->getParent()].noalloc_tables.lookup(name))
        {
          for(Use& use : noalloc_table->getInitializer()->operands())
          {
            for(Function* target : targets_for(noalloc_table,
              use.getOperandNo(), PONY_MD_NOALLOC_VIRTUAL_TARGETS))
            {
              callers[target].insert(f);

              if(is_scalar_only_noinline_noalloc(target, mod))
                continue;

              if((target->getParent() != mod) &&
                target->hasFnAttribute(PONY_ATTR_GENERATED) &&
                !target->hasFnAttribute(PONY_ATTR_NEEDS_FFI))
              {
                prep.imports.insert(target);
                prep.virtual_edges[f].insert(target);
              }

              state.add(target);
            }
          }
        }
      }
      else if(call->isIndirectCall() && call->hasFnAttr(PONY_ATTR_NOALLOC))
      {
        // Indirect PONY_ATTR_NOALLOC calls without a virtual-target table
        // (such as genident/genreference).
        FunctionType* type = call->getFunctionType();
        auto& same_type = state.noalloc_callers[type];

        if(same_type.empty())
        {
          for(Function* target : noalloc_functions)
          {
            if(pony::can_be_target(type, target->getFunctionType(),
              mod->getDataLayout()))
            {
              noalloc_calls[target].push_back({mod, type});
              state.add(target);
            }
          }
        }

        same_type.insert(f);
      }

      if(!has_virtual)
        continue;

      GlobalVariable* table = modules[f->getParent()].tables.lookup(
        call->getFnAttr(PONY_ATTR_VIRTUAL_CALL).getValueAsString());
      pony_assert(table != nullptr);
      virtual_calls.insert(call);

      for(Use& use : table->getInitializer()->operands())
      {
        for(Function* target : targets_for(table, use.getOperandNo(),
          PONY_MD_VIRTUAL_TARGETS))
        {
          target->addFnAttr(PONY_ATTR_VIRTUAL_TARGET, target->getName());
          modules[target->getParent()].add(target);
          callers[target].insert(f);

          // ThinLTO imports functions only through call edges in the module
          // summary, not through descriptor references. Compare against `mod`
          // rather than `f->getParent()` so another module importing `f`
          // transitively imports `target` from `f->getParent()` too.
          if((target->getParent() != mod) &&
            target->hasFnAttribute(PONY_ATTR_GENERATED) &&
            !target->hasFnAttribute(PONY_ATTR_NEEDS_FFI))
          {
            prep.imports.insert(target);
            prep.virtual_edges[f].insert(target);
          }

          // LTO can inline or inspect this one here too.
          state.add(target);
        }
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
        look_at(entry.first, entry.second,
          entry.second.work.pop_back_val());
        changed = true;
      }
    }
  }

  for(size_t i = 0; i < suspects.size(); i++)
  {
    auto it = callers.find(suspects[i]);

    if(it != callers.end())
      suspects.insert(it->second.begin(), it->second.end());

    for(auto& [mod, type] : noalloc_calls.lookup(suspects[i]))
    {
      auto& same_type = modules[mod].noalloc_callers[type];
      suspects.insert(same_type.begin(), same_type.end());
      same_type.clear();
    }
  }

  auto has_suspect = [&](GlobalVariable* table)
  {
    return any_of(table->getInitializer()->operands(), [&](Use& use) {
      return any_of(
        targets_for(table, use.getOperandNo(), PONY_MD_VIRTUAL_TARGETS),
        [&](Function* target) { return suspects.contains(target); }); });
  };

  // Every function that one of these calls can run has a check of its own now.
  for(CallBase* call : virtual_calls)
  {
    StringRef name = call->getFnAttr(PONY_ATTR_VIRTUAL_CALL).getValueAsString();
    bool recorded = has_suspect(modules[call->getModule()].tables.lookup(name));
    call->addFnAttr(recorded ? Attribute::get(call->getContext(),
      PONY_ATTR_RECORDED_CALL, name) :
      Attribute::get(call->getContext(), PONY_ATTR_NOALLOC));
    call->removeFnAttr(PONY_ATTR_VIRTUAL_CALL);
  }

  for(auto& entry : modules)
  {
    SmallPtrSet<Constant*, 8> tables;
    LLVMContext& context = entry.first->getContext();
    NamedMDNode* lists =
      entry.first->getOrInsertNamedMetadata(PONY_MD_CALL_TARGETS);

    if(entry.second.target_names != nullptr)
      tables.insert(entry.second.target_names);

    for(auto& table : entry.second.noalloc_tables)
      tables.insert(table.second);

    for(auto& table : entry.second.tables)
    {
      tables.insert(table.second);
      MDNode* node = table.second->getMetadata(PONY_MD_VIRTUAL_TARGETS);
      SmallVector<Metadata*, 16> list = {node->getOperand(0)};

      for(Use& use : table.second->getInitializer()->operands())
      {
        unsigned i = use.getOperandNo();

        for(Function* target : targets_for(table.second, i,
          PONY_MD_VIRTUAL_TARGETS))
        {
          list.push_back(MDString::get(context, target->getName()));
          list.push_back(node->getOperand(i + 1));
        }
      }

      lists->addOperand(MDNode::get(context, list));
    }

    // mark_virtual_call always adds a PONY_MD_NOALLOC_VIRTUAL_TARGETS table in
    // the same module before attaching PONY_ATTR_NOALLOC_VIRTUAL_CALL.
    if(!entry.second.noalloc_tables.empty())
    {
      for(Function& f : *entry.first)
      {
        for(Instruction& inst : instructions(f))
        {
          if(auto* call = dyn_cast<CallBase>(&inst))
            call->removeFnAttr(PONY_ATTR_NOALLOC_VIRTUAL_CALL);
        }
      }
    }

    removeFromUsedLists(*entry.first, [&](Constant* value) {
      return tables.contains(value);
    });

    for(Constant* table : tables)
      cast<GlobalVariable>(table)->eraseFromParent();
  }

  return prep;
}

// Declares cross-module virtual targets that build_summary adds to this
// module's call edges. Must run before AssignGUIDPass so each new declaration
// gets a GUID before build_summary and WriteBitcodeToFile run.
static void declare_virtual_targets(Module& mod, const NoAllocPrep& prep)
{
  SmallSetVector<Function*, 16> missing;

  for(Function& caller : mod)
  {
    auto it = prep.virtual_edges.find(&caller);

    if(it == prep.virtual_edges.end())
      continue;

    for(Function* target : it->second)
    {
      if((target->getParent() != &mod) && !target->hasLocalLinkage() &&
        (mod.getFunction(target->getName()) == nullptr))
        missing.insert(target);
    }
  }

  for(Function* target : missing)
  {
    Function* ref = Function::Create(target->getFunctionType(),
      GlobalValue::ExternalLinkage, target->getAddressSpace(),
      target->getName(), &mod);
    ref->setCallingConv(target->getCallingConv());
    ref->setVisibility(target->getVisibility());
  }
}

// Builds the summary that a ThinLTO link uses to decide what to import. A
// function in `prep.imports` gets imported even if it's big or \noinline\.
// Also adds synthetic summary call edges from `prep.virtual_edges` to virtual
// targets so ThinLTO imports them along the call graph.
static ModuleSummaryIndex build_summary(Module& mod, const NoAllocPrep& prep)
{
  SmallVector<std::pair<Function*, AttributeList>, 16> changed;

  for(Function& f : mod)
  {
    if(!prep.imports.contains(&f))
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

  for(Function& caller : mod)
  {
    auto it = prep.virtual_edges.find(&caller);

    if(it == prep.virtual_edges.end())
      continue;

    ValueInfo vi = index.getValueInfo(caller.getGUID());

    if(!vi || vi.getSummaryList().empty())
      continue;

    auto* fs = dyn_cast<FunctionSummary>(vi.getSummaryList().front().get());

    if(fs == nullptr)
      continue;

    SmallDenseSet<GlobalValue::GUID, 8> existing;

    for(const FunctionSummary::EdgeTy& edge : fs->calls())
      existing.insert(edge.first.getGUID());

    for(Function* target : it->second)
    {
      Function* ref = nullptr;

      if(target->getParent() == &mod)
        ref = target;
      else if(!target->hasLocalLinkage())
        ref = mod.getFunction(target->getName());

      if((ref != nullptr) && existing.insert(ref->getGUID()).second)
        fs->addCall({index.getOrInsertValueInfo(ref), CalleeInfo()});
    }
  }

  // Only the summary says so. The functions keep their own attributes.
  for(auto& entry : changed)
    entry.first->setAttributes(entry.second);

  return index;
}

static bool write_module_bitcode(compile_t* c, Module& mod,
  const NoAllocPrep& prep, const char* file_bc, errors_t* errors)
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
    declare_virtual_targets(mod, prep);

    AssignGUIDPass::runOnModule(mod);

    ModuleSummaryIndex index = build_summary(mod, prep);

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

void gensplit_prepare_gc_modules(LLVMModuleRef* raw_modules, size_t count)
{
  SmallVector<Module*, 16> modules;
  modules.reserve(count);
  for(size_t i = 0; i < count; i++)
    modules.push_back(unwrap(raw_modules[i]));

  pony::gc_redirect::DefinitionTable definitions;
  StringMap<SmallVector<Function*, 4>> decls_by_name;
  SmallVector<std::pair<Function*, Function*>, 32> all_pairs;
  SmallPtrSet<const Function*, 32> collecting_fns;

  for(Module* mod : modules)
  {
    for(Function& f : *mod)
    {
      if(f.getName().empty())
        continue;
      if(f.isDeclaration())
        decls_by_name[f.getName()].push_back(&f);
      else
        definitions.record(f);
    }

    pony::gc_redirect::collect_gc_pairs(*mod, all_pairs, &collecting_fns);
  }

  if(all_pairs.empty())
    return;

  DenseMap<Module*, SmallVector<WeakTrackingVH, 8>> dead_frame_seeds;
  pony::gc_redirect::CrossModuleContext ctx{definitions, decls_by_name};
  pony::gc_redirect::optimize_gc_pairs(all_pairs, /*early=*/true,
    [&](Module* mod, Value* seed) { dead_frame_seeds[mod].push_back(seed); },
    &ctx);

  for(Module* mod : modules)
  {
    auto it = dead_frame_seeds.find(mod);
    if(it != dead_frame_seeds.end())
      pony::gc_redirect::cleanup_dead_gc_frames(*mod, it->second);
  }

  // Stamp attributes after cleanup_dead_gc_frames so dead pony.gc.record
  // inline-asm calls (which have getCalledFunction() == nullptr) do not make
  // can_allocate return true. Reject collecting calls in can_allocate so a
  // later ThinLTO redirect of an unredirected collecting call cannot introduce
  // an allocation into a PONY_ATTR_GC_ALLOC_FREE function.
  SmallPtrSet<Function*, 32> allocation_free;
  SmallPtrSet<Function*, 32> collection_free;
  for(Module* mod : modules)
  {
    for(Function& f : *mod)
    {
      if(!pony::gc_redirect::is_exact_known_def(&f, &definitions))
        continue;
      if(!pony::gc_redirect::can_allocate(&f, /*early=*/true, allocation_free,
        &definitions, &collecting_fns))
        f.addFnAttr(PONY_ATTR_GC_ALLOC_FREE);
      if(f.hasFnAttribute(PONY_ATTR_GC_COLLECTING) &&
        !pony::gc_redirect::can_collect(&f, collection_free, &definitions))
        f.addFnAttr(PONY_ATTR_GC_COLLECT_FREE);
    }
  }

  for(Module* mod : modules)
  {
    for(Function& decl : *mod)
    {
      if(!decl.isDeclaration() || decl.getName().empty())
        continue;
      Function* def = definitions.lookup_unique(decl.getName());
      if(def == nullptr || !pony::gc_redirect::is_matching_decl(&decl, def))
        continue;
      if(def->hasFnAttribute(PONY_ATTR_GC_ALLOC_FREE))
        decl.addFnAttr(PONY_ATTR_GC_ALLOC_FREE);
      if(def->hasFnAttribute(PONY_ATTR_GC_COLLECT_FREE))
        decl.addFnAttr(PONY_ATTR_GC_COLLECT_FREE);
    }
  }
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

  if(!c->opt->fat_lto && c->opt->release && count > 1)
  {
    SmallVector<LLVMModuleRef, 16> raw_modules;
    raw_modules.reserve(count);
    for(size_t i = 0; i < count; i++)
      raw_modules.push_back(c->per_module_states[i].module);
    gensplit_prepare_gc_modules(raw_modules.data(), raw_modules.size());
  }

  NoAllocPrep prep;

  if(!c->opt->fat_lto && c->has_noalloc)
    prep = prepare_noalloc_modules(c);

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

    if(!write_module_bitcode(c, mod, prep, file_bc, errors))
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
