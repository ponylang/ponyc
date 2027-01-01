#include "llvm_config_begin.h"

#include <llvm/IR/Constants.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/Intrinsics.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Module.h>
#include <llvm/IRReader/IRReader.h>
#include <llvm/Linker/Linker.h>
#include <llvm/MC/MCSubtargetInfo.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Target/TargetOptions.h>
#include <llvm/TargetParser/RISCVTargetParser.h>
#include <llvm/TargetParser/X86TargetParser.h>

#include "llvm_config_end.h"

#include <stdio.h>
#include <string.h>
#include "codegen.h"
#include "genopt.h"
#include "ponyassert.h"

using namespace llvm;

LLVMTargetMachineRef codegen_machine(LLVMTargetRef target, pass_opt_t* opt)
{
  std::optional<Reloc::Model> reloc;

  if(opt->pic)
    reloc = Reloc::PIC_;

  CodeGenOptLevel opt_level =
    opt->release ? CodeGenOptLevel::Aggressive : CodeGenOptLevel::None;

  TargetOptions options;

  if(opt->abi != NULL)
    options.MCOptions.ABIName = opt->abi;

  Target* t = reinterpret_cast<Target*>(target);

  TargetMachine* m = t->createTargetMachine(Triple(opt->triple), opt->cpu,
    opt->features, options, reloc, std::nullopt, opt_level, false);

  return reinterpret_cast<LLVMTargetMachineRef>(m);
}

// Returns whether cpu names a processor that the target can generate code for.
// On x86 and RISC-V the CPU must also match the triple's bit width; LLVM stops
// with a fatal error when it doesn't. These use the same rule as clang's
// -target-cpu, so an x86 or RISC-V CPU accepted here is also accepted when
// compiling C shims. Other targets are checked against LLVM's processor list,
// which accepts some names that clang rejects. Returns false when the triple
// has no registered target.
bool codegen_cpu_is_valid(const char* triple_str, const char* cpu)
{
  Triple triple(triple_str);

  if(triple.getArch() == Triple::x86_64)
    return X86::parseArchX86(cpu, true) != X86::CK_None;

  if(triple.getArch() == Triple::x86)
    return X86::parseArchX86(cpu, false) != X86::CK_None;

  if(triple.isRISCV())
    return RISCV::parseCPU(cpu, triple.isArch64Bit());

  std::string error;
  const Target* t = TargetRegistry::lookupTarget(triple, error);
  if(t == nullptr)
    return false;

  // Build the subtarget with the default CPU. Building it with an unknown CPU
  // makes LLVM print a warning, and building it with "help" makes LLVM print
  // its CPU list.
  std::unique_ptr<MCSubtargetInfo> sti(
    t->createMCSubtargetInfo(triple, "", ""));
  if(sti == nullptr)
    return false;

  return sti->isCPUStringValid(cpu);
}

char* codegen_filter_host_features(const char* triple_str,
  const char* features)
{
  if(features == nullptr || features[0] == '\0')
    return LLVMCreateMessage("");

  Triple triple(triple_str);
  std::string error;
  const Target* t = TargetRegistry::lookupTarget(triple, error);
  if(t == nullptr)
    return LLVMCreateMessage(features);

  std::unique_ptr<MCSubtargetInfo> sti(
    t->createMCSubtargetInfo(triple, "", ""));
  if(sti == nullptr)
    return LLVMCreateMessage(features);

  ArrayRef<SubtargetFeatureKV> table = sti->getAllProcessorFeatures();

  std::string result;
  StringRef remaining(features);

  while(!remaining.empty())
  {
    auto [token, rest] = remaining.split(',');
    remaining = rest;

    if(token.empty())
      continue;

    StringRef name = token.drop_front(
      (token[0] == '+' || token[0] == '-') ? 1 : 0);

    auto it = std::lower_bound(table.begin(), table.end(), name);
    if(it != table.end() && StringRef(it->key()) == name)
    {
      if(!result.empty())
        result += ',';
      result += token;
    }
  }

  return LLVMCreateMessage(result.c_str());
}

void LLVMSetUnsafeAlgebra(LLVMValueRef inst)
{
  unwrap<Instruction>(inst)->setHasAllowReassoc(true);
}

void LLVMSetNoUnsignedWrap(LLVMValueRef inst)
{
  unwrap<BinaryOperator>(inst)->setHasNoUnsignedWrap(true);
}

void LLVMSetNoSignedWrap(LLVMValueRef inst)
{
  unwrap<BinaryOperator>(inst)->setHasNoSignedWrap(true);
}

void LLVMSetIsExact(LLVMValueRef inst)
{
  unwrap<BinaryOperator>(inst)->setIsExact(true);
}

LLVMValueRef LLVMConstNaN(LLVMTypeRef type)
{
  Type* t = unwrap<Type>(type);

  Value* nan = ConstantFP::getNaN(t);
  return wrap(nan);
}

LLVMValueRef LLVMConstInf(LLVMTypeRef type, bool negative)
{
  Type* t = unwrap<Type>(type);

  Value* inf = ConstantFP::getInfinity(t, negative);
  return wrap(inf);
}

LLVMModuleRef LLVMParseIRFileInContext(LLVMContextRef ctx, const char* file)
{
  SMDiagnostic diag;

  return wrap(parseIRFile(file, diag, *unwrap(ctx)).release());
}

int LLVMPrintModuleToFd(LLVMModuleRef module, int fd)
{
  raw_fd_ostream out(fd, /*shouldClose=*/true);
  unwrap(module)->print(out, nullptr);

  // Close before clearing the error. A failed close is then reported, and the
  // destructor has no error left to treat as fatal.
  out.close();
  int err = out.has_error() ? out.error().value() : 0;
  out.clear_error();
  return err;
}

// From LLVM internals.
static MDNode* extractMDNode(MetadataAsValue* mdv)
{
  Metadata* md = mdv->getMetadata();
  pony_assert(isa<MDNode>(md) || isa<ConstantAsMetadata>(md));

  MDNode* n = dyn_cast<MDNode>(md);
  if(n != NULL)
    return n;

  return MDNode::get(mdv->getContext(), md);
}

bool LLVMHasMetadataStr(LLVMValueRef val, const char* str)
{
  Value* v = unwrap<Value>(val);
  Instruction* i = dyn_cast<Instruction>(v);

  if(i != NULL)
    return i->getMetadata(str) != NULL;

  return cast<GlobalObject>(v)->getMetadata(str) != NULL;
}

void LLVMSetMetadataStr(LLVMValueRef val, const char* str, LLVMValueRef node)
{
  pony_assert(node != NULL);

  MDNode* n = extractMDNode(unwrap<MetadataAsValue>(node));
  Value* v = unwrap<Value>(val);
  Instruction* i = dyn_cast<Instruction>(v);

  if(i != NULL)
    i->setMetadata(str, n);
  else
    cast<GlobalObject>(v)->setMetadata(str, n);
}

void LLVMMDNodeReplaceOperand(LLVMValueRef parent, unsigned i,
  LLVMValueRef node)
{
  pony_assert(parent != NULL);
  pony_assert(node != NULL);

  MDNode *pn = extractMDNode(unwrap<MetadataAsValue>(parent));
  MDNode *cn = extractMDNode(unwrap<MetadataAsValue>(node));
  pn->replaceOperandWith(i, cn);
}

LLVMValueRef LLVMMemcpy(LLVMModuleRef module, bool ilp32)
{
  Module* m = unwrap(module);

  Type* params[3];
  params[0] = PointerType::get(m->getContext(), 0);
  params[1] = params[0];
  params[2] = Type::getIntNTy(m->getContext(), ilp32 ? 32 : 64);

  return wrap(Intrinsic::getOrInsertDeclaration(m, Intrinsic::memcpy, {params, 3}));
}

LLVMValueRef LLVMMemmove(LLVMModuleRef module, bool ilp32)
{
  Module* m = unwrap(module);

  Type* params[3];
  params[0] = PointerType::get(m->getContext(), 0);
  params[1] = params[0];
  params[2] = Type::getIntNTy(m->getContext(), ilp32 ? 32 : 64);

  return wrap(Intrinsic::getOrInsertDeclaration(m, Intrinsic::memmove, {params, 3}));
}

LLVMValueRef LLVMLifetimeStart(LLVMModuleRef module, LLVMTypeRef type)
{
  Module* m = unwrap(module);

  Type* t[1] = { unwrap(type) };
  return wrap(Intrinsic::getOrInsertDeclaration(m, Intrinsic::lifetime_start, t));
}

LLVMValueRef LLVMLifetimeEnd(LLVMModuleRef module, LLVMTypeRef type)
{
  Module* m = unwrap(module);

  Type* t[1] = { unwrap(type) };
  return wrap(Intrinsic::getOrInsertDeclaration(m, Intrinsic::lifetime_end, t));
}

LLVMValueRef LLVMBuildAlignedLoad(LLVMBuilderRef b, LLVMTypeRef t, LLVMValueRef p, uint64_t align, const char* name)
{
  return wrap(unwrap(b)->CreateAlignedLoad(unwrap(t), unwrap(p), MaybeAlign(align), name));
}

LLVMValueRef LLVMBuildAlignedStore(LLVMBuilderRef b, LLVMValueRef v, LLVMValueRef p, uint64_t align)
{
  return wrap(unwrap(b)->CreateAlignedStore(unwrap(v), unwrap(p), MaybeAlign(align)));
}
