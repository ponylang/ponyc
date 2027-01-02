#include <gtest/gtest.h>

#include <functional>
#include <string>
#include <vector>

#include "llvm_config_begin.h"
#include <gc_calls.h>
#include <lto_attributes.h>
#include <lto_metadata.h>
#include <llvm/Analysis/ModuleSummaryAnalysis.h>
#include <llvm/Analysis/ProfileSummaryInfo.h>
#include <llvm/AsmParser/Parser.h>
#include <llvm/Bitcode/BitcodeWriter.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Verifier.h>
#include <llvm/LTO/LTO.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Support/Caching.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/Threading.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Target/TargetMachine.h>
#include <llvm/TargetParser/Host.h>
#include <llvm/Transforms/IPO/DeadArgumentElimination.h>
#include <llvm/Transforms/IPO/MergeFunctions.h>
#include <llvm/Transforms/Scalar/SimplifyCFG.h>
#include <llvm/Transforms/Utils/AssignGUID.h>
#include "llvm_config_end.h"

// On OpenBSD, gensplit.h brings in FREAD and FWRITE macros that conflict
// with enum names in LLVM's RuntimeLibcalls.h.
#include <codegen/gensplit.h>

namespace
{
class GcCalls : public testing::Test
{
protected:
  llvm::LLVMContext ctx;
  std::unique_ptr<llvm::Module> module;

  // Analysis managers registered with a PassBuilder and with each other, for
  // running passes that need function or loop analyses.
  struct Analyses
  {
    llvm::PassBuilder passes;
    llvm::LoopAnalysisManager loops;
    llvm::FunctionAnalysisManager functions;
    llvm::CGSCCAnalysisManager sccs;
    llvm::ModuleAnalysisManager modules;

    Analyses()
    {
      passes.registerLoopAnalyses(loops);
      passes.registerFunctionAnalyses(functions);
      passes.registerCGSCCAnalyses(sccs);
      passes.registerModuleAnalyses(modules);
      passes.crossRegisterProxies(loops, functions, sccs, modules);
    }
  };

  // Parses `body` into `module`, followed by a pony.gc.pairs table that pairs
  // the two functions in `pairs`. An empty `pairs` adds no table.
  void parse(const std::string& body,
    const std::string& pairs = "ptr @work, ptr @collect")
  {
    std::string table = pairs.empty() ? "" :
      "\n@entries = constant [2 x ptr] [" + pairs + "], !" PONY_MD_GC_PAIRS
      " !0\n"
      "!0 = !{}\n";
    llvm::SMDiagnostic diagnostic;
    module = llvm::parseAssemblyString(body + table, diagnostic, ctx);
    ASSERT_NE(nullptr, module) << diagnostic.getMessage().str();
  }

  // Parses `body` as parse() does, runs OptimizeGcCalls(early) on it, and
  // checks that the result verifies.
  void optimize_module(const std::string& body, bool early,
    const std::string& pairs = "ptr @work, ptr @collect")
  {
    ASSERT_NO_FATAL_FAILURE(parse(body, pairs));
    llvm::ModuleAnalysisManager analyses;
    pony::OptimizeGcCalls(early).run(*module, analyses);
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  }

  // An ordinary method that doesn't use its noundef %a, with a debug record
  // for %a, and the debug metadata it needs.
  static constexpr const char* work_with_debug_record =
    "define ptr @work(ptr noundef %a, ptr %b) !dbg !10 {\n"
    "  call void @llvm.dbg.value(metadata ptr %a, metadata !11,"
    " metadata !DIExpression()), !dbg !12\n"
    "  ret ptr %b\n}\n"
    "declare void @llvm.dbg.value(metadata, metadata, metadata)\n"
    "!llvm.dbg.cu = !{!2}\n!llvm.module.flags = !{!5}\n"
    "!2 = distinct !DICompileUnit(language: DW_LANG_C, file: !3,"
    " emissionKind: FullDebug)\n"
    "!3 = !DIFile(filename: \"t.pony\", directory: \"\")\n"
    "!5 = !{i32 2, !\"Debug Info Version\", i32 3}\n"
    "!10 = distinct !DISubprogram(name: \"work\", scope: !3, file: !3,"
    " type: !14, unit: !2, spFlags: DISPFlagDefinition)\n"
    "!14 = !DISubroutineType(types: !{})\n"
    "!11 = !DILocalVariable(name: \"a\", arg: 1, scope: !10, file: !3,"
    " type: !13)\n"
    "!13 = !DIBasicType(name: \"ptr\", size: 64,"
    " encoding: DW_ATE_address)\n"
    "!12 = !DILocation(line: 1, scope: !10)";

  // An ordinary method that reads part of an aggregate parameter, its copy,
  // and a caller that passes `argument` to the copy.
  struct AggregateCase
  {
    const char* type;
    const char* read;
    const char* argument;
  };

  void optimize_aggregate(const AggregateCase& c, bool early)
  {
    std::string type = c.type;
    ASSERT_NO_FATAL_FAILURE(optimize_module(
      "define ptr @work(" + type + " %a) {\n  " + c.read +
      "\n  ret ptr %p\n}\n"
      "define ptr @collect(" + type + " %a, ptr %parent) {\n"
      "  %r = call ptr @work(" + type + " %a)\n  ret ptr %r\n}\n"
      "define ptr @caller() {\n"
      "  %r = call ptr @collect(" + c.argument + ", ptr null)\n"
      "  ret ptr %r\n}\n", early));
  }

  // A function body that uses both parameters. When the copy has this body, a
  // call stays on the copy only when it passes poison or undef for a parameter
  // the ordinary method uses.
  static constexpr const char* uses_both =
    "%same = icmp eq ptr %a, %b\n"
    "  %r = select i1 %same, ptr %a, ptr %b\n"
    "  ret ptr %r";

  // Optimizes a pair whose ordinary method is `work_definition` and whose copy
  // has the body `copy_body`, with one caller that passes `args` and a null
  // parent to the copy.
  void optimize_with_caller(const std::string& work_definition,
    const std::string& copy_body, const std::string& args, bool early)
  {
    ASSERT_NO_FATAL_FAILURE(optimize_module(work_definition + "\n"
      "define ptr @collect(ptr %a, ptr %b, ptr %parent) { " + copy_body +
      " }\n"
      "define ptr @caller(ptr %x, ptr %y) {\n"
      "  %r = call ptr @collect(" + args + ", ptr null)\n"
      "  ret ptr %r\n}\n", early));
  }

  llvm::Function* callee_of_caller()
  {
    auto* call = llvm::dyn_cast<llvm::CallInst>(
      &module->getFunction("caller")->getEntryBlock().front());
    return call == nullptr ? nullptr : call->getCalledFunction();
  }
};

TEST_F(GcCalls, RecursiveCallKeepsItsComputedArguments)
{
  ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
    define ptr @work(ptr %a, ptr %b, i1 %base) { ret ptr %a }
    define ptr @collect(ptr %a, ptr %b, i1 %base, ptr %frame) {
      %r = call ptr @collect(ptr %b, ptr %a, i1 true, ptr %frame)
      ret ptr %r
    }
  )", false));
  auto* fn = module->getFunction("collect");
  auto* call = llvm::dyn_cast<llvm::CallInst>(&fn->getEntryBlock().front());
  ASSERT_NE(nullptr, call);
  EXPECT_EQ(module->getFunction("work"), call->getCalledFunction());
  ASSERT_EQ(3u, call->arg_size());
  EXPECT_EQ(fn->getArg(1), call->getArgOperand(0));
  EXPECT_EQ(fn->getArg(0), call->getArgOperand(1));
  EXPECT_TRUE(llvm::cast<llvm::ConstantInt>(call->getArgOperand(2))->isOne());
}

TEST_F(GcCalls, CallRewriteAllowsAnAttributedParameterGivenAValue)
{
  std::pair<const char*, const char*> cases[] = {
    {"define ptr @work(ptr dereferenceable(8) %a, ptr %b) { ret ptr %a }",
      "ret ptr %a"},
    {"define ptr @work(ptr dereferenceable(8) %a, ptr %b) { ret ptr %b }",
      uses_both}};
  for(bool early : {false, true})
  {
    for(auto& [work, copy] : cases)
    {
      SCOPED_TRACE(std::string(early ? "early " : "late ") + copy);
      ASSERT_NO_FATAL_FAILURE(optimize_with_caller(work, copy, "ptr %x, ptr %y",
        early));
      EXPECT_EQ(module->getFunction("work"), callee_of_caller());
      EXPECT_TRUE(module->getFunction("work")->getAttributes()
        .hasParamAttr(0, llvm::Attribute::Dereferenceable));
    }
  }
}

TEST_F(GcCalls, CallRewriteChecksEachCallSite)
{
  for(bool early : {false, true})
  {
    SCOPED_TRACE(early ? "early" : "late");
    ASSERT_NO_FATAL_FAILURE(optimize_module(
      std::string("define ptr @work(ptr %a, ptr %b) { ret ptr %a }\n"
      "define ptr @collect(ptr %a, ptr %b, ptr %parent) {\n  ") + uses_both +
      R"(
      }
      define ptr @poisoned(ptr %y) {
        %r = call ptr @collect(ptr poison, ptr %y, ptr null)
        ret ptr %r
      }
      define ptr @clean(ptr %x, ptr %y) {
        %r = call ptr @collect(ptr %x, ptr %y, ptr null)
        ret ptr %r
      }
    )", early));
    for(auto [caller, callee] : {std::pair{"poisoned", "collect"},
      std::pair{"clean", "work"}})
    {
      auto* call = llvm::dyn_cast<llvm::CallInst>(
        &module->getFunction(caller)->getEntryBlock().front());
      ASSERT_NE(nullptr, call) << caller;
      EXPECT_EQ(module->getFunction(callee), call->getCalledFunction())
        << caller;
    }
  }
}

TEST_F(GcCalls, CallRewriteDeclinesAPoisonArgumentTheOrdinaryReads)
{
  for(bool early : {false, true})
  {
    for(const char* args :
      {"ptr poison, ptr %y", "ptr %x, ptr poison", "ptr undef, ptr %y"})
    {
      SCOPED_TRACE(std::string(early ? "early " : "late ") + args);
      ASSERT_NO_FATAL_FAILURE(optimize_with_caller(
        std::string("define ptr @work(ptr %a, ptr %b) {\n  ") + uses_both +
          "\n}",
        uses_both, args, early));
      EXPECT_EQ(module->getFunction("collect"), callee_of_caller());
    }
  }
}

TEST_F(GcCalls, CallRewriteDropsUBImplyingAttributesOnAPoisonedParameter)
{
  std::pair<const char*, llvm::Attribute::AttrKind> attributes[] = {
    {"noundef", llvm::Attribute::NoUndef},
    {"dereferenceable(8)", llvm::Attribute::Dereferenceable},
    {"dereferenceable_or_null(8)", llvm::Attribute::DereferenceableOrNull}};
  for(bool early : {false, true})
  {
    for(auto [attribute, kind] : attributes)
    {
      for(const char* args : {"ptr poison, ptr %y", "ptr undef, ptr %y"})
      {
        SCOPED_TRACE(std::string(early ? "early " : "late ") + attribute +
          " " + args);
        ASSERT_NO_FATAL_FAILURE(optimize_with_caller(
          std::string("define ptr @work(ptr ") + attribute +
            " %a, ptr %b) { ret ptr %b }",
          uses_both, args, early));
        EXPECT_EQ(module->getFunction("work"), callee_of_caller());
        EXPECT_FALSE(module->getFunction("work")->getAttributes()
          .hasParamAttr(0, kind));
      }
    }
  }
}

TEST_F(GcCalls, CallRewriteDropsAttributesOnlyAtThePoisonedPosition)
{
  for(bool early : {false, true})
  {
    for(const char* first : {"", "noundef "})
    {
      SCOPED_TRACE(std::string(early ? "early " : "late ") + first);
      ASSERT_NO_FATAL_FAILURE(optimize_with_caller(
        std::string("define ptr @work(ptr ") + first +
          "%a, ptr noundef %b) { ret ptr %a }",
        uses_both, "ptr %x, ptr poison", early));
      llvm::Function* work = module->getFunction("work");
      EXPECT_EQ(work, callee_of_caller());
      EXPECT_FALSE(work->getAttributes().hasParamAttr(1,
        llvm::Attribute::NoUndef));
      EXPECT_EQ(*first != '\0', work->getAttributes().hasParamAttr(0,
        llvm::Attribute::NoUndef));
    }
  }
}

TEST_F(GcCalls, CallRewriteAllowsAPoisonParentFrame)
{
  for(bool early : {false, true})
  {
    SCOPED_TRACE(early ? "early" : "late");
    ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
      define ptr @work(ptr %a, ptr %b) { ret ptr %a }
      define ptr @collect(ptr %a, ptr %b, ptr %parent) {
        %top = icmp eq ptr %parent, null
        %r = select i1 %top, ptr %a, ptr %b
        ret ptr %r
      }
      define ptr @caller(ptr %x, ptr %y) {
        %r = call ptr @collect(ptr %x, ptr %y, ptr poison)
        ret ptr %r
      }
    )", early));
    EXPECT_EQ(module->getFunction("work"), callee_of_caller());
  }
}

TEST_F(GcCalls,
  CallRewriteDeclinesAndKeepsAttributesWhenAPoisonedParameterIsUsed)
{
  // The call passes poison for a parameter @work uses and for an unused
  // noundef parameter, in both orders.
  std::pair<const char*, unsigned> cases[] = {
    {"define ptr @work(ptr %a, ptr noundef %b) { ret ptr %a }", 1},
    {"define ptr @work(ptr noundef %a, ptr %b) { ret ptr %b }", 0}};
  for(bool early : {false, true})
  {
    for(auto [work, unused] : cases)
    {
      SCOPED_TRACE(std::string(early ? "early " : "late ") + work);
      ASSERT_NO_FATAL_FAILURE(optimize_with_caller(work, uses_both,
        "ptr poison, ptr poison", early));
      EXPECT_EQ(module->getFunction("collect"), callee_of_caller());
      EXPECT_TRUE(module->getFunction("work")->getAttributes()
        .hasParamAttr(unused, llvm::Attribute::NoUndef));
    }
  }
}

TEST_F(GcCalls, CallRewriteAllowsPoisonFreeConstants)
{
  AggregateCase cases[] = {
    {"ptr", "%p = getelementptr i8, ptr %a, i64 0", "ptr null"},
    {"{ptr, ptr}", "%p = extractvalue {ptr, ptr} %a, 0",
      "{ptr, ptr} {ptr null, ptr null}"},
    {"{ptr, ptr}", "%p = extractvalue {ptr, ptr} %a, 0",
      "{ptr, ptr} zeroinitializer"}};
  for(bool early : {false, true})
  {
    for(const AggregateCase& c : cases)
    {
      SCOPED_TRACE(std::string(early ? "early " : "late ") + c.argument);
      ASSERT_NO_FATAL_FAILURE(optimize_aggregate(c, early));
      EXPECT_EQ(module->getFunction("work"), callee_of_caller());
    }
  }
}

TEST_F(GcCalls, CallRewriteKeepsAttributesOnAParameterGivenNull)
{
  for(bool early : {false, true})
  {
    SCOPED_TRACE(early ? "early" : "late");
    ASSERT_NO_FATAL_FAILURE(optimize_with_caller(
      "define ptr @work(ptr noundef %a, ptr %b) { ret ptr %b }",
      uses_both, "ptr null, ptr %y", early));
    EXPECT_EQ(module->getFunction("work"), callee_of_caller());
    EXPECT_TRUE(module->getFunction("work")->getAttributes()
      .hasParamAttr(0, llvm::Attribute::NoUndef));
  }
}

TEST_F(GcCalls, CallRewriteDeclinesAnAggregateWithAPoisonElement)
{
  AggregateCase cases[] = {
    {"{ptr, ptr}", "%p = extractvalue {ptr, ptr} %a, 0",
      "{ptr, ptr} {ptr poison, ptr null}"},
    {"{ptr, ptr}", "%p = extractvalue {ptr, ptr} %a, 0",
      "{ptr, ptr} {ptr undef, ptr null}"},
    {"{{ptr, ptr}, ptr}", "%p = extractvalue {{ptr, ptr}, ptr} %a, 0, 0",
      "{{ptr, ptr}, ptr} {{ptr, ptr} {ptr poison, ptr null}, ptr null}"},
    {"[2 x ptr]", "%p = extractvalue [2 x ptr] %a, 1",
      "[2 x ptr] [ptr null, ptr poison]"},
    {"<2 x ptr>", "%p = extractelement <2 x ptr> %a, i64 0",
      "<2 x ptr> <ptr poison, ptr null>"}};
  for(bool early : {false, true})
  {
    for(const AggregateCase& c : cases)
    {
      SCOPED_TRACE(std::string(early ? "early " : "late ") + c.argument);
      ASSERT_NO_FATAL_FAILURE(optimize_aggregate(c, early));
      EXPECT_EQ(module->getFunction("collect"), callee_of_caller());
    }
  }
}

TEST_F(GcCalls,
  CallRewriteDropsUBImplyingAttributesOnAParameterGivenAPoisonAggregate)
{
  for(bool early : {false, true})
  {
    SCOPED_TRACE(early ? "early" : "late");
    ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
      define ptr @work({ptr, ptr} noundef %a, ptr %b) { ret ptr %b }
      define ptr @collect({ptr, ptr} %a, ptr %b, ptr %parent) {
        %r = call ptr @work({ptr, ptr} %a, ptr %b)
        ret ptr %r
      }
      define ptr @caller(ptr %y) {
        %r = call ptr @collect({ptr, ptr} {ptr poison, ptr null}, ptr %y,
          ptr null)
        ret ptr %r
      }
    )", early));
    EXPECT_EQ(module->getFunction("work"), callee_of_caller());
    EXPECT_FALSE(module->getFunction("work")->getAttributes()
      .hasParamAttr(0, llvm::Attribute::NoUndef));
  }
}

TEST_F(GcCalls, CallRewriteDeclinesAValueForAParameterOnlyTheOrdinaryReads)
{
  for(bool early : {false, true})
  {
    SCOPED_TRACE(early ? "early" : "late");
    ASSERT_NO_FATAL_FAILURE(optimize_with_caller(
      "define ptr @work(ptr %a, ptr %b) { ret ptr %a }", "ret ptr %b",
      "ptr %x, ptr %y", early));
    EXPECT_EQ(module->getFunction("collect"), callee_of_caller());
  }
}

TEST_F(GcCalls, CallRewriteAllowsAValueForAParameterNeitherReads)
{
  for(bool early : {false, true})
  {
    SCOPED_TRACE(early ? "early" : "late");
    ASSERT_NO_FATAL_FAILURE(optimize_with_caller(
      "define ptr @work(ptr noundef %a, ptr %b) { ret ptr %b }", "ret ptr %b",
      "ptr %x, ptr %y", early));
    EXPECT_EQ(module->getFunction("work"), callee_of_caller());
    EXPECT_FALSE(module->getFunction("work")->getAttributes()
      .hasParamAttr(0, llvm::Attribute::NoUndef));
  }
}

TEST_F(GcCalls, CallRewriteCombinesWhatEveryRedirectedCallPasses)
{
  // @poisoned passes poison for %a and @valued passes a value. When both call
  // the copy, %a's debug record must point at poison whichever call is
  // redirected last, whether or not the copy uses %a. When only @valued calls
  // it, the record keeps %a.
  const char* poisoned_call =
    "define ptr @poisoned(ptr %y) {\n"
    "  %r = call ptr @collect(ptr poison, ptr %y, ptr null)\n"
    "  ret ptr %r\n}\n";
  const char* valued_call =
    "define ptr @valued(ptr %x, ptr %y) {\n"
    "  %r = call ptr @collect(ptr %x, ptr %y, ptr null)\n"
    "  ret ptr %r\n}\n";
  struct Case
  {
    const char* copy_body;
    bool has_poisoned_caller;
  };
  Case cases[] = {
    {uses_both, true},
    {"ret ptr %b", true},
    {"ret ptr %b", false}};
  for(bool early : {false, true})
  {
    for(const Case& c : cases)
    {
      std::vector<std::string> orders;
      if(c.has_poisoned_caller)
      {
        orders.push_back(std::string(poisoned_call) + valued_call);
        orders.push_back(std::string(valued_call) + poisoned_call);
      } else {
        orders.push_back(valued_call);
      }
      for(const std::string& callers : orders)
      {
        SCOPED_TRACE(std::string(early ? "early\n" : "late\n") +
          c.copy_body + "\n" + callers);
        ASSERT_NO_FATAL_FAILURE(optimize_module(
          std::string(work_with_debug_record) + "\n"
          "define ptr @collect(ptr %a, ptr %b, ptr %parent) {\n  " +
          c.copy_body + "\n}\n" + callers, early));
        llvm::Function* work = module->getFunction("work");
        for(const char* caller : {"poisoned", "valued"})
        {
          llvm::Function* fn = module->getFunction(caller);
          if(fn == nullptr)
            continue;
          auto* call = llvm::dyn_cast<llvm::CallInst>(
            &fn->getEntryBlock().front());
          ASSERT_NE(nullptr, call) << caller;
          EXPECT_EQ(work, call->getCalledFunction()) << caller;
        }
        EXPECT_FALSE(work->getAttributes().hasParamAttr(0,
          llvm::Attribute::NoUndef));
        EXPECT_EQ(c.has_poisoned_caller,
          !work->getArg(0)->isUsedByMetadata());
      }
    }
  }
}

TEST_F(GcCalls, CallRewriteBuildsTheRedirectedCallWithoutItsAttributes)
{
  for(bool early : {false, true})
  {
    SCOPED_TRACE(early ? "early" : "late");
    ASSERT_NO_FATAL_FAILURE(optimize_with_caller(
      "define ptr @work(ptr noundef %a, ptr %b) { ret ptr %b }", "ret ptr %b",
      "ptr noundef %x, ptr %y", early));
    llvm::Function* work = module->getFunction("work");
    ASSERT_EQ(work, callee_of_caller());
    auto* call = llvm::cast<llvm::CallInst>(
      &module->getFunction("caller")->getEntryBlock().front());
    EXPECT_FALSE(call->getAttributes().hasParamAttr(0,
      llvm::Attribute::NoUndef));
    EXPECT_FALSE(work->getAttributes().hasParamAttr(0,
      llvm::Attribute::NoUndef));
  }
}

TEST_F(GcCalls, CallRewritePoisonsDebugInfoForAPoisonedUnusedParameter)
{
  for(bool early : {false, true})
  {
    for(bool poison : {true, false})
    {
      SCOPED_TRACE(std::string(early ? "early " : "late ") +
        (poison ? "poison" : "value"));
      ASSERT_NO_FATAL_FAILURE(optimize_with_caller(work_with_debug_record,
        "ret ptr %b", poison ? "ptr poison, ptr %y" : "ptr %x, ptr %y",
        early));
      llvm::Function* work = module->getFunction("work");
      EXPECT_EQ(work, callee_of_caller());
      // The values that the debug records in @work point at.
      std::vector<llvm::Value*> locations;
      for(auto& block : *work)
        for(auto& inst : block)
        {
          for(llvm::DbgVariableRecord& record :
            llvm::filterDbgVars(inst.getDbgRecordRange()))
            locations.push_back(record.getVariableLocationOp(0));
          if(auto* value = llvm::dyn_cast<llvm::DbgValueInst>(&inst))
            locations.push_back(value->getVariableLocationOp(0));
        }
      ASSERT_EQ(1u, locations.size());
      if(poison)
        EXPECT_TRUE(llvm::isa<llvm::PoisonValue>(locations[0]));
      else
        EXPECT_EQ(work->getArg(0), locations[0]);
    }
  }
}

TEST_F(GcCalls, CallRewriteRequiresTheCopyToAddOneParameter)
{
  std::pair<const char*, const char*> cases[] = {
    {"define ptr @collect(ptr %a, ptr %b, ptr %parent, ptr %extra) {"
      " ret ptr %b }", "ptr %x, ptr %y, ptr null, ptr null"},
    {"define ptr @collect(ptr %a, ptr %b) { ret ptr %b }", "ptr %x, ptr %y"}};
  for(bool early : {false, true})
  {
    for(auto [copy, args] : cases)
    {
      SCOPED_TRACE(std::string(early ? "early " : "late ") + copy);
      ASSERT_NO_FATAL_FAILURE(optimize_module(
        "define ptr @work(ptr %a, ptr %b) { ret ptr %b }\n" +
        std::string(copy) + "\n"
        "define ptr @caller(ptr %x, ptr %y) {\n"
        "  %r = call ptr @collect(" + std::string(args) + ")\n"
        "  ret ptr %r\n}\n", early));
      EXPECT_EQ(module->getFunction("collect"), callee_of_caller());
    }
  }
}

TEST_F(GcCalls, CallRewriteAllowsAPoisonArgumentNothingReads)
{
  std::pair<const char*, llvm::Attribute::AttrKind> attributes[] = {
    {"", llvm::Attribute::None},
    {"nonnull", llvm::Attribute::NonNull},
    {"align 8", llvm::Attribute::Alignment}};
  for(bool early : {false, true})
  {
    for(auto [attribute, kind] : attributes)
    {
      SCOPED_TRACE(std::string(early ? "early " : "late ") + attribute);
      ASSERT_NO_FATAL_FAILURE(optimize_with_caller(
        std::string("define ptr @work(ptr ") + attribute +
          " %a, ptr %b) { ret ptr %b }",
        "ret ptr %b", "ptr poison, ptr %y", early));
      EXPECT_EQ(module->getFunction("work"), callee_of_caller());
      // Passing poison to a nonnull or align parameter gives poison, not
      // undefined behavior, and @work doesn't use %a, so both attributes stay.
      if(kind != llvm::Attribute::None)
        EXPECT_TRUE(module->getFunction("work")->getAttributes()
          .hasParamAttr(0, kind));
    }
  }
}

TEST_F(GcCalls, CallRewriteDeclinesWhenTheOrdinaryCanAllocate)
{
  const char* works[] = {
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "define ptr @work(ptr %a, ptr %b) {\n"
    "  %p = call ptr @pony_alloc_small(ptr %a, i32 0)\n  ret ptr %p\n}",
    "define ptr @work(ptr %a, ptr %b) {\n"
    "  %p = call ptr %b()\n  ret ptr %p\n}",
    "define ptr @work(ptr %a, ptr %b) {\n"
    "  store ptr %a, ptr %b\n  ret ptr %a\n}"};
  for(bool early : {false, true})
  {
    for(const char* work : works)
    {
      SCOPED_TRACE(std::string(early ? "early\n" : "late\n") + work);
      ASSERT_NO_FATAL_FAILURE(optimize_with_caller(
        std::string("declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n") + work,
        "%poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
        "  %r = call ptr @work(ptr %a, ptr %b)\n  ret ptr %r",
        "ptr %x, ptr %y", early));
      EXPECT_EQ(module->getFunction("collect"), callee_of_caller());
    }
  }
}

TEST_F(GcCalls, CallRewriteKeepsACallThatNeedsThePoll)
{
  for(bool early : {false, true})
  {
    SCOPED_TRACE(early ? "early" : "late");
    ASSERT_NO_FATAL_FAILURE(optimize_module(
      "define ptr @work(ptr %a) { ret ptr %a }\n"
      "define ptr @collect(ptr %a, ptr %parent) { ret ptr %a }\n"
      "define ptr @caller(ptr %x) {\n"
      "  %r = call ptr @collect(ptr %x, ptr null) \"" PONY_ATTR_GC_NEEDS_POLL
      "\"\n"
      "  ret ptr %r\n}\n"
      "define ptr @other(ptr %x) {\n"
      "  %r = call ptr @collect(ptr %x, ptr null)\n"
      "  ret ptr %r\n}\n", early));
    EXPECT_EQ(module->getFunction("collect"), callee_of_caller());
    auto* other = llvm::dyn_cast<llvm::CallInst>(
      &module->getFunction("other")->getEntryBlock().front());
    ASSERT_NE(nullptr, other);
    EXPECT_EQ(module->getFunction("work"), other->getCalledFunction());
  }
}

TEST_F(GcCalls, CallRewriteAllowsAPonyStoreOnlyEarly)
{
  for(bool early : {false, true})
  {
    SCOPED_TRACE(early ? "early" : "late");
    ASSERT_NO_FATAL_FAILURE(optimize_with_caller(
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @work(ptr %a, ptr %b) !" PONY_MD_ABI " !0 {\n"
      "  store ptr %a, ptr %b\n  ret ptr %a\n}",
      "%poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  %r = call ptr @work(ptr %a, ptr %b)\n  ret ptr %r",
      "ptr %x, ptr %y", early));
    EXPECT_EQ(module->getFunction(early ? "work" : "collect"),
      callee_of_caller());
  }
}

// Calls to memory intrinsics. Each one writes to %b.
static const char* const memory_intrinsics[] = {
  "call void @llvm.memmove.p0.p0.i64(ptr %b, ptr %a, i64 8, i1 false)",
  "call void @llvm.memcpy.p0.p0.i64(ptr %b, ptr %a, i64 8, i1 false)",
  "call void @llvm.memset.p0.i64(ptr %b, i8 0, i64 8, i1 false)"};

TEST_F(GcCalls, CallRewriteAllowsAPonyMemoryIntrinsicOnlyEarly)
{
  for(bool early : {false, true})
  {
    for(const char* intrinsic : memory_intrinsics)
    {
      SCOPED_TRACE(std::string(early ? "early\n" : "late\n") + intrinsic);
      ASSERT_NO_FATAL_FAILURE(optimize_with_caller(
        std::string("declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
        "define ptr @work(ptr %a, ptr %b) !" PONY_MD_ABI " !0 {\n"
        "  ") + intrinsic + "\n  ret ptr %a\n}",
        "%poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
        "  %r = call ptr @work(ptr %a, ptr %b)\n  ret ptr %r",
        "ptr %x, ptr %y", early));
      EXPECT_EQ(module->getFunction(early ? "work" : "collect"),
        callee_of_caller());
    }
  }
}

TEST_F(GcCalls, CallRewriteDeclinesAMemoryIntrinsicOutsidePonyCode)
{
  for(bool early : {false, true})
  {
    for(const char* intrinsic : memory_intrinsics)
    {
      SCOPED_TRACE(std::string(early ? "early\n" : "late\n") + intrinsic);
      ASSERT_NO_FATAL_FAILURE(optimize_with_caller(
        std::string("declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
        "define ptr @work(ptr %a, ptr %b) {\n  ") + intrinsic +
        "\n  ret ptr %a\n}",
        "%poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
        "  %r = call ptr @work(ptr %a, ptr %b)\n  ret ptr %r",
        "ptr %x, ptr %y", early));
      EXPECT_EQ(module->getFunction("collect"), callee_of_caller());
    }
  }
}

TEST_F(GcCalls, CallRewriteDeclinesOtherWritesNextToAMemoryIntrinsic)
{
  // Codegen checks a store of references with ponyint_gc_native_store before
  // it copies them.
  const std::string others[] = {
    "call void @ponyint_gc_native_store(ptr %b)",
    "%p = call ptr @pony_alloc_small(ptr %a, i32 0)",
    "call void @llvm.masked.store.v2i64.p0(<2 x i64> zeroinitializer, ptr %b,"
    " <2 x i1> <i1 true, i1 false>)"};
  const std::string intrinsic = memory_intrinsics[0];
  for(bool early : {false, true})
  {
    for(const std::string& other : others)
    {
      for(const std::string& body :
        {other + "\n  " + intrinsic, intrinsic + "\n  " + other})
      {
        SCOPED_TRACE((early ? "early\n" : "late\n") + body);
        ASSERT_NO_FATAL_FAILURE(optimize_with_caller(
          "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
          "declare void @ponyint_gc_native_store(ptr)\n"
          "declare ptr @pony_alloc_small(ptr, i32)\n"
          "define ptr @work(ptr %a, ptr %b) !" PONY_MD_ABI " !0 {\n  " + body +
          "\n  ret ptr %a\n}",
          "%poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
          "  %r = call ptr @work(ptr %a, ptr %b)\n  ret ptr %r",
          "ptr %x, ptr %y", early));
        EXPECT_EQ(module->getFunction("collect"), callee_of_caller());
      }
    }
  }
}

TEST_F(GcCalls, CallRewriteAllowsAMemoryIntrinsicThatWritesToTheStack)
{
  for(bool early : {false, true})
  {
    SCOPED_TRACE(early ? "early" : "late");
    ASSERT_NO_FATAL_FAILURE(optimize_with_caller(
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @work(ptr %a, ptr %b) {\n"
      "  %slot = alloca i64\n"
      "  call void @llvm.memcpy.p0.p0.i64(ptr %slot, ptr %a, i64 8,"
      " i1 false)\n"
      "  %p = load ptr, ptr %slot\n  ret ptr %p\n}",
      "%poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  %r = call ptr @work(ptr %a, ptr %b)\n  ret ptr %r",
      "ptr %x, ptr %y", early));
    EXPECT_EQ(module->getFunction("work"), callee_of_caller());
  }
}

TEST_F(GcCalls, CallRewriteAllowsGcActorCall)
{
  for(bool early : {false, true})
  {
    SCOPED_TRACE(early ? "early" : "late");
    ASSERT_NO_FATAL_FAILURE(optimize_with_caller(
      "declare ptr @ponyint_gc_actor(ptr)\n"
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @work(ptr %a, ptr %b) {\n"
      "  %actor = call ptr @ponyint_gc_actor(ptr %a)\n"
      "  ret ptr %actor\n}",
      "%poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  %r = call ptr @work(ptr %a, ptr %b)\n  ret ptr %r",
      "ptr %x, ptr %y", early));
    EXPECT_EQ(module->getFunction("work"), callee_of_caller());
  }
}

TEST_F(GcCalls, CallRewriteAllowsNoIpaGcActorAndCopies)
{
  const char* defs =
    "declare ptr @pony_alloc(ptr, i64) \"" PONY_ATTR_GC_COLLECT_FREE "\"\n"
    "declare ptr @pony_ctx()\n"
    "declare void @ponyint_assert_fail()\n"
    "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
    "define internal ptr @ponyint_gc_actor(ptr %c) noipa { ret ptr %c }\n"
    "define internal ptr @actor_clone(ptr %c) noipa \""
    PONY_ATTR_GC_ACTOR_COPY "\" { ret ptr %c }\n"
    "define internal ptr @ctx_clone() noipa \""
    PONY_ATTR_PONY_CTX_COPY "\" { ret ptr null }\n";

  // can_allocate allows noipa ponyint_gc_actor and KeepGcActor copies.
  for(bool early : {false, true})
  {
    SCOPED_TRACE(early ? "can_allocate/early" : "can_allocate/late");
    ASSERT_NO_FATAL_FAILURE(optimize_with_caller(
      std::string(defs) +
      "define ptr @work(ptr %a, ptr %b) {\n"
      "  %c = call ptr @ctx_clone()\n"
      "  %a1 = call ptr @ponyint_gc_actor(ptr %c)\n"
      "  %a2 = call ptr @actor_clone(ptr %a1)\n"
      "  ret ptr %a2\n}",
      "%poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  %r = call ptr @work(ptr %a, ptr %b)\n  ret ptr %r",
      "ptr %x, ptr %y", early));
    EXPECT_EQ(module->getFunction("work"), callee_of_caller());
  }

  // can_collect allows noipa ponyint_gc_actor, KeepGcActor copies, pony_ctx,
  // and ponyint_assert_fail even when @work allocates. Only the early run uses
  // can_collect.
  ASSERT_NO_FATAL_FAILURE(optimize_with_caller(
    std::string(defs) +
    "define ptr @work(ptr %a, ptr %b) {\n"
    "  %p = call ptr @pony_alloc(ptr %a, i64 16)\n"
    "  ret ptr %p\n}",
    "%c1 = call ptr @pony_ctx()\n"
    "  %c2 = call ptr @ctx_clone()\n"
    "  %a1 = call ptr @ponyint_gc_actor(ptr %c1)\n"
    "  %a2 = call ptr @actor_clone(ptr %c2)\n"
    "  call void @ponyint_assert_fail()\n"
    "  %r = call ptr @work(ptr %a, ptr %b)\n  ret ptr %r",
    "ptr %x, ptr %y", true));
  EXPECT_EQ(module->getFunction("work"), callee_of_caller());
}

TEST_F(GcCalls, CallRewriteNeverPassesDeadArgumentPoisonToAReadParameter)
{
  // The copy never uses %a, so dead-argument elimination replaces the
  // caller's argument for it with poison. The ordinary method reads %a.
  for(bool early : {false, true})
  {
    SCOPED_TRACE(early ? "early" : "late");
    ASSERT_NO_FATAL_FAILURE(parse(R"(
    define internal ptr @work(ptr %a, ptr %b) { ret ptr %a }
    define internal ptr @collect(ptr %a, ptr %b, ptr %parent) { ret ptr %b }
    define ptr @caller(ptr %x, ptr %y) {
      %r = call ptr @collect(ptr %x, ptr %y, ptr null)
      ret ptr %r
    }
    )"));
    Analyses analyses;
    llvm::ModulePassManager pipeline;
    pipeline.addPass(llvm::DeadArgumentEliminationPass());
    pipeline.addPass(pony::OptimizeGcCalls(early));
    pipeline.run(*module, analyses.modules);
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    auto* call = llvm::dyn_cast<llvm::CallInst>(
      &module->getFunction("caller")->getEntryBlock().front());
    ASSERT_NE(nullptr, call);
    ASSERT_EQ(3u, module->getFunction("collect")->arg_size());
    ASSERT_TRUE(llvm::isa<llvm::PoisonValue>(call->getArgOperand(0)));
    EXPECT_EQ(module->getFunction("collect"), call->getCalledFunction());
  }
}

TEST_F(GcCalls, PurePrefixCannotClearInheritedCollectionDebt)
{
  ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
    define ptr @id(ptr %x) { ret ptr %x }
    define ptr @id_gc(ptr %x, ptr %parent) { ret ptr %x }
    declare ptr @ponyint_gc_poll(ptr, ptr, ptr)
    define ptr @work(ptr %ctx, ptr %parent) {
      %frame = call ptr @id_gc(ptr %parent, ptr %parent)
      %p = call ptr @ponyint_gc_poll(ptr %ctx, ptr %frame, ptr null)
      ret ptr %p
    }
  )", false, "ptr @id, ptr @id_gc"));
  auto* ret = llvm::cast<llvm::ReturnInst>(
    module->getFunction("work")->getEntryBlock().getTerminator());
  auto* poll = llvm::dyn_cast<llvm::CallInst>(ret->getReturnValue());
  ASSERT_NE(nullptr, poll);
  EXPECT_EQ(module->getFunction("ponyint_gc_poll"), poll->getCalledFunction());
  auto* prefix = llvm::dyn_cast<llvm::CallInst>(poll->getArgOperand(1));
  ASSERT_NE(nullptr, prefix);
  EXPECT_EQ(module->getFunction("id"), prefix->getCalledFunction());
}

TEST_F(GcCalls, FinalLinkReleasesThePrivateEntryTable)
{
  ASSERT_NO_FATAL_FAILURE(parse(R"(
    @entries = private constant [2 x ptr] [ptr @work, ptr @collect], !)"
      PONY_MD_GC_PAIRS R"( !0
    @keep = internal global i8 0
    @llvm.compiler.used = appending global [2 x ptr] [ptr @entries, ptr @keep], section "llvm.metadata"
    declare void @work()
    declare void @collect(ptr)
    !0 = !{}
  )", ""));
  llvm::ModuleAnalysisManager analyses;
  pony::LowerGcMaps().run(*module, analyses);
  EXPECT_EQ(nullptr, module->getNamedGlobal("entries"));
  auto* used = module->getNamedGlobal("llvm.compiler.used");
  ASSERT_NE(nullptr, used);
  ASSERT_EQ(1u, used->getInitializer()->getNumOperands());
  EXPECT_EQ(module->getNamedGlobal("keep"),
    used->getInitializer()->getOperand(0));
}

TEST_F(GcCalls, BorrowCleanupRemovesABorrowThatLLVMMerged)
{
  const std::string borrow = "call ptr asm sideeffect \"\", \"=r,0\"(ptr %p) "
    "\"" PONY_ATTR_GC_BORROW "\"\n";
  ASSERT_NO_FATAL_FAILURE(parse(
    "declare void @one(ptr)\ndeclare void @two(ptr)\n"
    "define void @f(i1 %c, ptr %p) {\n"
    "  br i1 %c, label %then, label %else\n"
    "then:\n  %a = " + borrow + "  call void @one(ptr %a)\n  ret void\n"
    "else:\n  %b = " + borrow + "  call void @two(ptr %b)\n  ret void\n}\n"
    "!llvm.module.flags = !{!1}\n"
    "!1 = !{i32 7, !\"" PONY_MODULE_FLAG_MIDBEHAVIOR_GC "\", i32 1}\n", ""));
  auto borrows = [&]
  {
    size_t count = 0;
    for(auto& inst : llvm::instructions(module->getFunction("f")))
      if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
        count += call->isInlineAsm() ? 1 : 0;
    return count;
  };
  ASSERT_EQ(2u, borrows());
  Analyses analyses;
  llvm::SimplifyCFGPass(llvm::SimplifyCFGOptions().hoistCommonInsts(true))
    .run(*module->getFunction("f"), analyses.functions);
  ASSERT_EQ(1u, borrows());
  pony::OptimizeGcCalls(false).run(*module, analyses.modules);
  EXPECT_EQ(0u, borrows());
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
}

TEST_F(GcCalls, BorrowCleanupKeepsUntaggedInlineAssembly)
{
  ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
    define ptr @work(ptr %p) {
      %root = call ptr asm sideeffect "", "=r,0"(ptr %p) ")"
        PONY_ATTR_GC_BORROW R"("
      %frame = call ptr asm sideeffect "", "=r,0"(ptr %root)
      ret ptr %frame
    }
    !llvm.module.flags = !{!1}
    !1 = !{i32 7, !")" PONY_MODULE_FLAG_MIDBEHAVIOR_GC R"(", i32 1}
  )", false, ""));
  auto* work = module->getFunction("work");
  auto* call = llvm::dyn_cast<llvm::CallInst>(&work->getEntryBlock().front());
  ASSERT_NE(nullptr, call);
  EXPECT_FALSE(call->getAttributes().hasFnAttr(PONY_ATTR_GC_BORROW));
  EXPECT_EQ(work->getArg(0), call->getArgOperand(0));
  EXPECT_EQ(work->getEntryBlock().getTerminator(), call->getNextNode());
}

TEST_F(GcCalls, NativeMapRequiresTheActualTracerAndAnUnaliasedRecord)
{
  for(const std::string mode : {"mapped", "different tracer", "escaped",
    "stack arguments", "aggregate return", "aggregate caller",
    "poison parent", "untagged record", "sideeffect record",
    "six arguments", "seven arguments"})
  {
    SCOPED_TRACE(mode);
    bool mapped = mode == "mapped" || mode == "six arguments";
    unsigned extra_count = mode == "six arguments" ? 4 :
      mode == "seven arguments" ? 5 : 0;
    std::string extra;
    std::string extra_types;
    std::string extra_args;
    for(unsigned i = 0; i < extra_count; i++)
    {
      extra += ", ptr %p" + std::to_string(i);
      extra_types += ", ptr";
      extra_args += ", ptr %root";
    }
    std::string type = mode == "aggregate return" ? "{i64, i64}" : "i64";
    std::string result = mode == "aggregate caller" ? "{i64, i64}" : "void";
    std::string ret = result == "void" ? "ret void" :
      "ret {i64, i64} zeroinitializer";
    std::string params = mode == "stack arguments" ?
      ", ptr %a, ptr %b, ptr %c, ptr %d, ptr %e" : "";
    std::string tracer = mode == "different tracer" ? "@other" : "@trace";
    std::string escape = mode == "escaped" ?
      "call void @escape(ptr %frame)\n" : "";
    std::string record_asm = mode == "untagged record" ?
      "%id = call ptr asm \"\", \"=r,0\"(ptr %frame)\n" :
      mode == "sideeffect record" ?
      "%id = call ptr asm sideeffect \"\", \"=r,0\"(ptr %frame) \""
        PONY_ATTR_GC_RECORD "\"\n" :
      "%id = call ptr asm \"\", \"=r,0\"(ptr %frame) \""
        PONY_ATTR_GC_RECORD "\"\n";
    ASSERT_NO_FATAL_FAILURE(parse(
      "target triple = \"x86_64-unknown-linux-gnu\"\n"
      "%F = type { ptr, ptr, ptr }\n"
      "!1 = !{ptr @trace, i32 3}\n"
      "declare void @trace(ptr, ptr)\ndeclare void @other(ptr, ptr)\n"
      "declare void @escape(ptr)\ndeclare " + type + " @plain(ptr" +
      extra_types + ")\n"
      "define " + type + " @collect(ptr %x" + extra + ", ptr %parent) { ret "
      + type + " zeroinitializer }\n"
      "define " + result + " @caller(ptr %parent, ptr %root" + params + ") {\n"
      "%frame = alloca %F\n%t = getelementptr %F, ptr %frame, i32 0, i32 1\n"
      "%r = getelementptr %F, ptr %frame, i32 0, i32 2\n"
      "store ptr %parent, ptr %frame\nstore ptr " + tracer + ", ptr %t\n"
      "store ptr %root, ptr %r\n" + escape + record_asm +
      "%x = call " + type + " @collect(ptr %root" + extra_args + ", ptr " +
      (mode == "poison parent" ? "poison" : "%id") + "), "
      "!" PONY_MD_GC_FRAME " !1\n" + ret + "\n}", "ptr @plain, ptr @collect"));
    Analyses analyses;
    pony::LowerGcMaps().run(*module, analyses.modules);
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    auto* caller = module->getFunction("caller");
    EXPECT_EQ(mapped, caller->hasGC());
    auto* target = module->getFunction("collect");
    llvm::CallInst* call = nullptr;
    for(auto* user : target->users())
      if(auto* inst = llvm::dyn_cast<llvm::CallInst>(user))
        call = inst;
    ASSERT_NE(nullptr, call);
    EXPECT_EQ(mapped, call->getOperandBundle("deopt").has_value());
  }
}

TEST_F(GcCalls, RedirectCleansUpDeadFrameRecordWithIdentityAsm)
{
  for(bool early : {false, true})
  {
    for(bool vectorized : {false, true})
    {
      SCOPED_TRACE(std::string(early ? "early" : "late") + "/" +
        (vectorized ? "vector" : "scalar"));
      std::string header_stores = vectorized ?
        "  store <2 x ptr> <ptr null, ptr @trace>, ptr %frame\n" :
        "  %t = getelementptr %F, ptr %frame, i32 0, i32 1\n"
        "  store ptr null, ptr %frame\n"
        "  store ptr @trace, ptr %t\n";
      ASSERT_NO_FATAL_FAILURE(parse(
        "%F = type { ptr, ptr, ptr }\n"
        "declare void @llvm.lifetime.start.p0(ptr)\n"
        "declare void @llvm.lifetime.end.p0(ptr)\n"
        "define private void @trace(ptr %ctx, ptr %f) { ret void }\n"
        "define i64 @work(i64 %n) { ret i64 %n }\n"
        "define i64 @collect(i64 %n, ptr %parent) { ret i64 %n }\n"
        "define i64 @caller(ptr %slot, i64 %n) {\n"
        "  %frame = alloca %F, align 8\n"
        "  call void @llvm.lifetime.start.p0(ptr %frame)\n" +
        header_stores +
        "  %r = getelementptr %F, ptr %frame, i32 0, i32 2\n"
        "  %root = load ptr, ptr %slot\n"
        "  %borrowed = call ptr asm sideeffect \"\", \"=r,0\"(ptr %root) \""
          PONY_ATTR_GC_BORROW "\"\n"
        "  store ptr %borrowed, ptr %r\n"
        "  %rec = call ptr asm \"\", \"=r,0\"(ptr %frame) \""
          PONY_ATTR_GC_RECORD "\"\n"
        "  %res = call i64 @collect(i64 %n, ptr %rec), !"
          PONY_MD_GC_FRAME " !1\n"
        "  call void @llvm.lifetime.end.p0(ptr %frame)\n"
        "  ret i64 %res\n"
        "}\n"
        "!1 = !{ptr @trace, i32 3}\n"
        "!llvm.module.flags = !{!2}\n"
        "!2 = !{i32 7, !\"" PONY_MODULE_FLAG_MIDBEHAVIOR_GC "\", i32 1}\n"));
      llvm::ModuleAnalysisManager analyses;
      auto preserved = pony::OptimizeGcCalls(early).run(*module, analyses);
      EXPECT_FALSE(preserved.areAllPreserved());
      ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
      auto* caller = module->getFunction("caller");
      ASSERT_NE(nullptr, caller);
      bool saw_work = false;
      for(auto& inst : caller->getEntryBlock())
      {
        EXPECT_FALSE(llvm::isa<llvm::AllocaInst>(&inst));
        EXPECT_FALSE(llvm::isa<llvm::StoreInst>(&inst));
        EXPECT_FALSE(llvm::isa<llvm::LoadInst>(&inst));
        EXPECT_FALSE(llvm::isa<llvm::LifetimeIntrinsic>(&inst));
        if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
        {
          EXPECT_FALSE(call->isInlineAsm());
          if(call->getCalledFunction() == module->getFunction("work"))
            saw_work = true;
        }
      }
      EXPECT_TRUE(saw_work);
      EXPECT_EQ(nullptr, module->getFunction("trace"));
    }
  }
}

TEST_F(GcCalls, RedirectCleansUpDeadFrameRecordWithoutIdentityAsm)
{
  for(bool early : {false, true})
  {
    SCOPED_TRACE(early ? "early" : "late");
    ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
      %F = type { ptr, ptr, ptr }
      declare void @llvm.lifetime.start.p0(ptr)
      declare void @llvm.lifetime.end.p0(ptr)
      define private void @trace(ptr %ctx, ptr %f) { ret void }
      define { i64, i64 } @work(i64 %n) {
        %a = insertvalue { i64, i64 } poison, i64 %n, 0
        %b = insertvalue { i64, i64 } %a, i64 %n, 1
        ret { i64, i64 } %b
      }
      define { i64, i64 } @collect(i64 %n, ptr %parent) {
        %a = insertvalue { i64, i64 } poison, i64 %n, 0
        %b = insertvalue { i64, i64 } %a, i64 %n, 1
        ret { i64, i64 } %b
      }
      define { i64, i64 } @caller(ptr %root, i64 %n) {
        %frame = alloca %F, align 8
        call void @llvm.lifetime.start.p0(ptr %frame)
        %t = getelementptr %F, ptr %frame, i32 0, i32 1
        %r = getelementptr %F, ptr %frame, i32 0, i32 2
        store ptr null, ptr %frame
        store ptr @trace, ptr %t
        store ptr %root, ptr %r
        %res = call { i64, i64 } @collect(i64 %n, ptr %frame)
        call void @llvm.lifetime.end.p0(ptr %frame)
        ret { i64, i64 } %res
      }
    )", early));
    auto* caller = module->getFunction("caller");
    ASSERT_NE(nullptr, caller);
    bool saw_work = false;
    for(auto& inst : caller->getEntryBlock())
    {
      EXPECT_FALSE(llvm::isa<llvm::AllocaInst>(&inst));
      EXPECT_FALSE(llvm::isa<llvm::StoreInst>(&inst));
      EXPECT_FALSE(llvm::isa<llvm::LifetimeIntrinsic>(&inst));
      if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
        saw_work |= call->getCalledFunction() == module->getFunction("work");
    }
    EXPECT_TRUE(saw_work);
    EXPECT_EQ(nullptr, module->getFunction("trace"));
  }
}

TEST_F(GcCalls, UnusedGcRecordFromInliningOrDaeIsCleanedUp)
{
  for(bool early : {false, true})
  {
    SCOPED_TRACE(early ? "early" : "late");
    ASSERT_NO_FATAL_FAILURE(parse(R"(
      %F = type { ptr, ptr, ptr }
      define private void @trace(ptr %ctx, ptr %f) { ret void }
      define void @caller(ptr %root) {
        %frame = alloca %F, align 8
        %t = getelementptr %F, ptr %frame, i32 0, i32 1
        %r = getelementptr %F, ptr %frame, i32 0, i32 2
        store ptr null, ptr %frame
        store ptr @trace, ptr %t
        store ptr %root, ptr %r
        %rec = call ptr asm "", "=r,0"(ptr %frame) ")" PONY_ATTR_GC_RECORD R"("
        ret void
      }
    )", ""));
    llvm::ModuleAnalysisManager analyses;
    auto preserved = pony::OptimizeGcCalls(early).run(*module, analyses);
    EXPECT_FALSE(preserved.areAllPreserved());
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    auto* caller = module->getFunction("caller");
    ASSERT_NE(nullptr, caller);
    EXPECT_EQ(1u, caller->getEntryBlock().size());
    EXPECT_EQ(nullptr, module->getFunction("trace"));
  }
}

TEST_F(GcCalls, NestedDeadGcFramesCollapseTransitively)
{
  ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
    %F = type { ptr, ptr, ptr }
    define private void @trace_outer(ptr %ctx, ptr %f) { ret void }
    define private void @trace_inner(ptr %ctx, ptr %f) { ret void }
    define void @work() { ret void }
    define void @collect(ptr %parent) { ret void }
    define void @caller(ptr %root1, ptr %root2) {
      %outer = alloca %F, align 8
      %ot = getelementptr %F, ptr %outer, i32 0, i32 1
      %or = getelementptr %F, ptr %outer, i32 0, i32 2
      store ptr null, ptr %outer
      store ptr @trace_outer, ptr %ot
      store ptr %root1, ptr %or
      %orec = call ptr asm "", "=r,0"(ptr %outer) ")" PONY_ATTR_GC_RECORD R"("
      %inner = alloca %F, align 8
      %it = getelementptr %F, ptr %inner, i32 0, i32 1
      %ir = getelementptr %F, ptr %inner, i32 0, i32 2
      store ptr %orec, ptr %inner
      store ptr @trace_inner, ptr %it
      store ptr %root2, ptr %ir
      %irec = call ptr asm "", "=r,0"(ptr %inner) ")" PONY_ATTR_GC_RECORD R"("
      call void @collect(ptr %irec)
      ret void
    }
  )", false));
  auto* caller = module->getFunction("caller");
  ASSERT_NE(nullptr, caller);
  for(auto& inst : caller->getEntryBlock())
  {
    EXPECT_FALSE(llvm::isa<llvm::AllocaInst>(&inst));
    EXPECT_FALSE(llvm::isa<llvm::StoreInst>(&inst));
    if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
      EXPECT_FALSE(call->isInlineAsm());
  }
  EXPECT_EQ(nullptr, module->getFunction("trace_outer"));
  EXPECT_EQ(nullptr, module->getFunction("trace_inner"));
}

TEST_F(GcCalls, DeadFrameCleanupKeepsUntaggedInlineAsm)
{
  ASSERT_NO_FATAL_FAILURE(parse(R"(
    %F = type { ptr, ptr }
    define void @caller() {
      %frame = alloca %F, align 8
      store ptr null, ptr %frame
      %untagged = call ptr asm "", "=r,0"(ptr %frame)
      %bundled = call ptr asm "", "=r,0"(ptr %frame) ")"
        PONY_ATTR_GC_RECORD R"(" [ "deopt"() ]
      ret void
    }
  )", ""));
  llvm::ModuleAnalysisManager analyses;
  auto preserved = pony::OptimizeGcCalls(false).run(*module, analyses);
  EXPECT_TRUE(preserved.areAllPreserved());
  ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  unsigned asms = 0;
  bool saw_store = false;
  for(auto& inst : module->getFunction("caller")->getEntryBlock())
  {
    saw_store |= llvm::isa<llvm::StoreInst>(&inst);
    if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
      asms += call->isInlineAsm();
  }
  EXPECT_EQ(2u, asms);
  EXPECT_TRUE(saw_store);

  ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
    %F = type { ptr, ptr }
    define void @work() { ret void }
    define void @collect(ptr %parent) { ret void }
    define void @caller(ptr %p) {
      %f1 = alloca %F, align 8
      store ptr null, ptr %f1
      %untagged = call ptr asm "", "=r,0"(ptr %f1)
      call void @collect(ptr %untagged)
      %f2 = alloca %F, align 8
      %side = call ptr asm sideeffect "", "=r,0"(ptr %p)
      store ptr %side, ptr %f2
      %rec = call ptr asm "", "=r,0"(ptr %f2) ")" PONY_ATTR_GC_RECORD R"("
      call void @collect(ptr %rec)
      ret void
    }
  )", true));
  unsigned allocas = 0;
  asms = 0;
  for(auto& inst : module->getFunction("caller")->getEntryBlock())
  {
    allocas += llvm::isa<llvm::AllocaInst>(&inst);
    if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
    {
      EXPECT_FALSE(pony::isGcRecord(*call));
      asms += call->isInlineAsm();
    }
  }
  EXPECT_EQ(1u, allocas);
  EXPECT_EQ(2u, asms);
}

TEST_F(GcCalls, DeadFrameCleanupRespectsOptNone)
{
  ASSERT_NO_FATAL_FAILURE(parse(R"(
    %F = type { ptr, ptr }
    define private void @trace(ptr %ctx, ptr %f) { ret void }
    define void @caller() noinline optnone {
      %frame = alloca %F, align 8
      %t = getelementptr %F, ptr %frame, i32 0, i32 1
      store ptr null, ptr %frame
      store ptr @trace, ptr %t
      %rec = call ptr asm "", "=r,0"(ptr %frame) ")" PONY_ATTR_GC_RECORD R"("
      ret void
    }
  )", ""));
  llvm::ModuleAnalysisManager analyses;
  auto preserved = pony::OptimizeGcCalls(false).run(*module, analyses);
  EXPECT_TRUE(preserved.areAllPreserved());
  ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_NE(nullptr, module->getFunction("trace"));
  bool saw_asm = false;
  for(auto& inst : module->getFunction("caller")->getEntryBlock())
    if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
      saw_asm |= call->isInlineAsm();
  EXPECT_TRUE(saw_asm);

  ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
    %F = type { ptr, ptr }
    define private void @trace(ptr %ctx, ptr %f) { ret void }
    define void @work() { ret void }
    define void @collect(ptr %parent) { ret void }
    define void @caller() noinline optnone {
      %frame = alloca %F, align 8
      %t = getelementptr %F, ptr %frame, i32 0, i32 1
      store ptr null, ptr %frame
      store ptr @trace, ptr %t
      %rec = call ptr asm "", "=r,0"(ptr %frame) ")" PONY_ATTR_GC_RECORD R"("
      call void @collect(ptr %rec)
      ret void
    }
  )", false));
  EXPECT_NE(nullptr, module->getFunction("trace"));
  unsigned allocas = 0;
  unsigned asms = 0;
  for(auto& inst : module->getFunction("caller")->getEntryBlock())
  {
    allocas += llvm::isa<llvm::AllocaInst>(&inst);
    if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
      asms += call->isInlineAsm();
  }
  EXPECT_EQ(1u, allocas);
  EXPECT_EQ(1u, asms);
}

TEST_F(GcCalls, DeadFrameCleanupPreservesSharedFrameWithLiveCaller)
{
  ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
    %F = type { ptr, ptr, ptr }
    declare void @other_collect(ptr)
    define private void @trace(ptr %ctx, ptr %f) { ret void }
    define void @work() { ret void }
    define void @collect(ptr %parent) { ret void }
    define void @caller(ptr %root) {
      %frame = alloca %F, align 8
      %t = getelementptr %F, ptr %frame, i32 0, i32 1
      %r = getelementptr %F, ptr %frame, i32 0, i32 2
      store ptr null, ptr %frame
      store ptr @trace, ptr %t
      store ptr %root, ptr %r
      %rec1 = call ptr asm "", "=r,0"(ptr %frame) ")" PONY_ATTR_GC_RECORD R"("
      call void @collect(ptr %rec1)
      %rec2 = call ptr asm "", "=r,0"(ptr %frame) ")" PONY_ATTR_GC_RECORD R"("
      call void @other_collect(ptr %rec2)
      ret void
    }
  )", false));
  auto* caller = module->getFunction("caller");
  unsigned allocas = 0;
  unsigned stores = 0;
  unsigned asms = 0;
  for(auto& inst : caller->getEntryBlock())
  {
    allocas += llvm::isa<llvm::AllocaInst>(&inst);
    stores += llvm::isa<llvm::StoreInst>(&inst);
    if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
      asms += call->isInlineAsm();
  }
  EXPECT_EQ(1u, allocas);
  EXPECT_EQ(3u, stores);
  EXPECT_EQ(1u, asms);
  EXPECT_NE(nullptr, module->getFunction("trace"));
}

TEST_F(GcCalls, DeadFrameCleanupPreservesNonWriteOnlyAllocasAndMultiLevelGeps)
{
  struct BlockingCase
  {
    const char* name;
    const char* extra;
    unsigned expected_allocas;
  };
  const BlockingCase cases[] = {
    {"load", "%v = load ptr, ptr %r\nstore ptr %v, ptr %out\n", 1u},
    {"escape_store", "store ptr %frame, ptr %out\n", 1u},
    {"poison_dest_store", "store ptr %frame, ptr poison\n", 1u},
    {"volatile_store", "store volatile ptr null, ptr %frame\n", 1u},
    {"atomic_store",
      "store atomic ptr null, ptr %frame monotonic, align 8\n", 1u},
    {"live_dest_alloca",
      "%inner = alloca ptr, align 8\n"
      "store ptr %frame, ptr %inner\n"
      "call void @live_use(ptr %inner)\n", 2u},
    {"memcpy_source",
      "call void @llvm.memcpy.p0.p0.i64("
      "ptr %out, ptr %frame, i64 8, i1 false)\n", 1u},
    {"volatile_memcpy",
      "call void @llvm.memcpy.p0.p0.i64("
      "ptr %frame, ptr %out, i64 8, i1 true)\n", 1u},
    {"bundled_memcpy",
      "call void @llvm.memcpy.p0.p0.i64("
      "ptr %frame, ptr %out, i64 8, i1 false) [ \"deopt\"() ]\n", 1u},
    {"select_memcpy",
      "%sel = select i1 %c, ptr %frame, ptr %out\n"
      "call void @llvm.memcpy.p0.p0.i64("
      "ptr %sel, ptr %root, i64 8, i1 false)\n", 1u},
    {"bundled_lifetime",
      "call void @llvm.lifetime.start.p0(ptr %frame) [ \"deopt\"() ]\n", 1u},
  };
  for(const BlockingCase& c : cases)
  {
    SCOPED_TRACE(c.name);
    ASSERT_NO_FATAL_FAILURE(optimize_module(
      std::string(
        "%F = type { ptr, ptr, ptr }\n"
        "declare void @live_use(ptr)\n"
        "declare void @llvm.lifetime.start.p0(ptr)\n"
        "declare void @llvm.memcpy.p0.p0.i64(ptr, ptr, i64, i1)\n"
        "define private void @trace(ptr %ctx, ptr %f) { ret void }\n"
        "define void @work() { ret void }\n"
        "define void @collect(ptr %parent) { ret void }\n"
        "define void @caller(i1 %c, ptr %root, ptr %out) {\n"
        "  %frame = alloca %F, align 8\n"
        "  %t = getelementptr %F, ptr %frame, i32 0, i32 1\n"
        "  %r = getelementptr %F, ptr %frame, i32 0, i32 2\n"
        "  store ptr null, ptr %frame\n"
        "  store ptr @trace, ptr %t\n"
        "  store ptr %root, ptr %r\n") +
      c.extra +
      "  %rec = call ptr asm \"\", \"=r,0\"(ptr %frame) \""
        PONY_ATTR_GC_RECORD "\"\n"
      "  call void @collect(ptr %rec)\n"
      "  ret void\n}\n", false));
    unsigned allocas = 0;
    for(auto& inst : module->getFunction("caller")->getEntryBlock())
    {
      allocas += llvm::isa<llvm::AllocaInst>(&inst);
      if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
        EXPECT_FALSE(pony::isGcRecord(*call));
    }
    EXPECT_EQ(c.expected_allocas, allocas);
    EXPECT_NE(nullptr, module->getFunction("trace"));
  }

  ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
    define void @work() { ret void }
    define void @collect(ptr swifterror %parent) { ret void }
    define void @caller() {
      %se = alloca swifterror ptr, align 8
      store ptr null, ptr %se
      call void @collect(ptr swifterror %se)
      ret void
    }
  )", false));
  unsigned swifterror_allocas = 0;
  for(auto& inst : module->getFunction("caller")->getEntryBlock())
    swifterror_allocas += llvm::isa<llvm::AllocaInst>(&inst);
  EXPECT_EQ(1u, swifterror_allocas);

  ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
    %F = type { ptr, { ptr, ptr } }
    define private void @trace(ptr %ctx, ptr %f) { ret void }
    define void @work() { ret void }
    define void @collect(ptr %parent) { ret void }
    define void @caller(ptr %root) {
      %frame = alloca %F, align 8
      %as = addrspacecast ptr %frame to ptr addrspace(1)
      %back = addrspacecast ptr addrspace(1) %as to ptr
      %inner = getelementptr %F, ptr %back, i32 0, i32 1
      %t = getelementptr { ptr, ptr }, ptr %inner, i32 0, i32 0
      %r = getelementptr { ptr, ptr }, ptr %inner, i32 0, i32 1
      store ptr null, ptr %back
      store ptr @trace, ptr %t
      store ptr %root, ptr %r
      call void @collect(ptr %back)
      ret void
    }
  )", false));
  for(auto& inst : module->getFunction("caller")->getEntryBlock())
  {
    EXPECT_FALSE(llvm::isa<llvm::AllocaInst>(&inst));
    EXPECT_FALSE(llvm::isa<llvm::StoreInst>(&inst));
    EXPECT_FALSE(llvm::isa<llvm::GetElementPtrInst>(&inst));
    EXPECT_FALSE(llvm::isa<llvm::AddrSpaceCastInst>(&inst));
  }
  EXPECT_EQ(nullptr, module->getFunction("trace"));
}

TEST_F(GcCalls, DeadFrameCleanupErasesPhiAndSelectSunkFrames)
{
  // SimplifyCFG sinks identical frame stores (including field 0) behind
  // PHINodes into a join block.
  for(bool with_record : {false, true})
  {
    SCOPED_TRACE(with_record ? "with_record" : "bare");
    std::string pass_frame = with_record ?
      "  %rec = call ptr asm \"\", \"=r,0\"(ptr %f.sink) \""
        PONY_ATTR_GC_RECORD "\"\n"
      "  call void @collect(ptr %rec)\n" :
      "  call void @collect(ptr %f.sink)\n";
    ASSERT_NO_FATAL_FAILURE(optimize_module(
      "%F = type { ptr, ptr, ptr }\n"
      "define private void @trace(ptr %ctx, ptr %f) { ret void }\n"
      "define void @work() { ret void }\n"
      "define void @collect(ptr %parent) { ret void }\n"
      "define void @caller(i1 %cond, ptr %root) {\n"
      "entry:\n"
      "  %f1 = alloca %F, align 8\n"
      "  %f2 = alloca %F, align 8\n"
      "  br i1 %cond, label %then, label %else\n"
      "then:\n"
      "  %t1 = getelementptr %F, ptr %f1, i32 0, i32 1\n"
      "  %r1 = getelementptr %F, ptr %f1, i32 0, i32 2\n"
      "  br label %join\n"
      "else:\n"
      "  %t2 = getelementptr %F, ptr %f2, i32 0, i32 1\n"
      "  %r2 = getelementptr %F, ptr %f2, i32 0, i32 2\n"
      "  br label %join\n"
      "join:\n"
      "  %t.sink = phi ptr [ %t1, %then ], [ %t2, %else ]\n"
      "  %r.sink = phi ptr [ %r1, %then ], [ %r2, %else ]\n"
      "  %f.sink = phi ptr [ %f1, %then ], [ %f2, %else ]\n"
      "  store ptr null, ptr %f.sink\n"
      "  store ptr @trace, ptr %t.sink\n"
      "  store ptr %root, ptr %r.sink\n" +
      pass_frame +
      "  ret void\n}\n", false));
    for(auto& bb : *module->getFunction("caller"))
    {
      for(auto& inst : bb)
      {
        EXPECT_FALSE(llvm::isa<llvm::AllocaInst>(&inst));
        EXPECT_FALSE(llvm::isa<llvm::StoreInst>(&inst));
        EXPECT_FALSE(llvm::isa<llvm::PHINode>(&inst));
      }
    }
    EXPECT_EQ(nullptr, module->getFunction("trace"));
  }

  ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
    %F = type { ptr, ptr }
    define private void @trace(ptr %ctx, ptr %f) { ret void }
    define void @work() { ret void }
    define void @collect(ptr %parent) { ret void }
    define void @caller(i1 %cond) {
      %f1 = alloca %F, align 8
      %f2 = alloca %F, align 8
      %sel = select i1 %cond, ptr %f1, ptr %f2
      %t = getelementptr %F, ptr %sel, i32 0, i32 1
      store ptr null, ptr %sel
      store ptr @trace, ptr %t
      %rec = call ptr asm "", "=r,0"(ptr %sel) ")" PONY_ATTR_GC_RECORD R"("
      call void @collect(ptr %rec)
      ret void
    }
  )", false));
  for(auto& inst : module->getFunction("caller")->getEntryBlock())
  {
    EXPECT_FALSE(llvm::isa<llvm::AllocaInst>(&inst));
    EXPECT_FALSE(llvm::isa<llvm::StoreInst>(&inst));
    EXPECT_FALSE(llvm::isa<llvm::SelectInst>(&inst));
  }
  EXPECT_EQ(nullptr, module->getFunction("trace"));

  ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
    %F = type { ptr, ptr }
    define private void @trace(ptr %ctx, ptr %f) { ret void }
    define void @work() { ret void }
    define void @collect(ptr %parent) { ret void }
    define void @caller(i1 %cond) {
    entry:
      %f = alloca %F, align 8
      br label %loop
    loop:
      %cur = phi ptr [ %f, %entry ], [ %next, %loop ]
      %t = getelementptr %F, ptr %cur, i32 0, i32 1
      store ptr null, ptr %cur
      store ptr @trace, ptr %t
      %next = select i1 %cond, ptr %cur, ptr poison
      br i1 %cond, label %loop, label %exit
    exit:
      call void @collect(ptr %cur)
      ret void
    }
  )", false));
  for(auto& bb : *module->getFunction("caller"))
  {
    for(auto& inst : bb)
    {
      EXPECT_FALSE(llvm::isa<llvm::AllocaInst>(&inst));
      EXPECT_FALSE(llvm::isa<llvm::StoreInst>(&inst));
      EXPECT_FALSE(llvm::isa<llvm::PHINode>(&inst));
      EXPECT_FALSE(llvm::isa<llvm::SelectInst>(&inst));
    }
  }
  EXPECT_EQ(nullptr, module->getFunction("trace"));

  ASSERT_NO_FATAL_FAILURE(parse(R"(
    %F = type { ptr, ptr }
    define private void @trace(ptr %ctx, ptr %f) { ret void }
    define void @caller(i1 %cond) {
    entry:
      %f1 = alloca %F, align 8
      %f2 = alloca %F, align 8
      br i1 %cond, label %then, label %else
    then:
      %t1 = getelementptr %F, ptr %f1, i32 0, i32 1
      store ptr null, ptr %f1
      store ptr @trace, ptr %t1
      %rec1 = call ptr asm "", "=r,0"(ptr %f1) ")" PONY_ATTR_GC_RECORD R"("
      br label %join
    else:
      %t2 = getelementptr %F, ptr %f2, i32 0, i32 1
      store ptr null, ptr %f2
      store ptr @trace, ptr %t2
      %rec2 = call ptr asm "", "=r,0"(ptr %f2) ")" PONY_ATTR_GC_RECORD R"("
      br label %join
    join:
      %unused = phi ptr [ %rec1, %then ], [ %rec2, %else ]
      ret void
    }
  )", ""));
  llvm::ModuleAnalysisManager analyses;
  auto preserved = pony::OptimizeGcCalls(false).run(*module, analyses);
  EXPECT_FALSE(preserved.areAllPreserved());
  ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  for(auto& bb : *module->getFunction("caller"))
  {
    for(auto& inst : bb)
    {
      EXPECT_FALSE(llvm::isa<llvm::AllocaInst>(&inst));
      EXPECT_FALSE(llvm::isa<llvm::StoreInst>(&inst));
      EXPECT_FALSE(llvm::isa<llvm::PHINode>(&inst));
    }
  }
  EXPECT_EQ(nullptr, module->getFunction("trace"));

  ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
    %F = type { ptr, ptr }
    define private void @trace(ptr %ctx, ptr %f) { ret void }
    define void @work() { ret void }
    define void @collect(ptr %parent) { ret void }
    define void @caller(i1 %cond, ptr %ext) {
      %f1 = alloca %F, align 8
      %sel = select i1 %cond, ptr %f1, ptr %ext
      store ptr @trace, ptr %sel
      call void @collect(ptr %f1)
      ret void
    }
  )", false));
  unsigned allocas = 0;
  unsigned stores = 0;
  for(auto& inst : module->getFunction("caller")->getEntryBlock())
  {
    allocas += llvm::isa<llvm::AllocaInst>(&inst);
    stores += llvm::isa<llvm::StoreInst>(&inst);
  }
  EXPECT_EQ(1u, allocas);
  EXPECT_EQ(1u, stores);
  EXPECT_NE(nullptr, module->getFunction("trace"));

  ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
    %F = type { ptr, ptr }
    declare void @live_use(ptr)
    define private void @trace(ptr %ctx, ptr %f) { ret void }
    define void @work() { ret void }
    define void @collect(ptr %parent) { ret void }
    define void @caller(i1 %cond) {
      %dead = alloca %F, align 8
      %live = alloca %F, align 8
      %sel = select i1 %cond, ptr %dead, ptr %live
      store ptr @trace, ptr %sel
      call void @collect(ptr %dead)
      call void @live_use(ptr %live)
      ret void
    }
  )", false));
  allocas = 0;
  stores = 0;
  for(auto& inst : module->getFunction("caller")->getEntryBlock())
  {
    allocas += llvm::isa<llvm::AllocaInst>(&inst);
    stores += llvm::isa<llvm::StoreInst>(&inst);
  }
  EXPECT_EQ(2u, allocas);
  EXPECT_EQ(1u, stores);
  EXPECT_NE(nullptr, module->getFunction("trace"));
}

TEST_F(GcCalls, DeadFrameCleanupRemovesMemcpyFromPrivateConstantGlobals)
{
  ASSERT_NO_FATAL_FAILURE(parse(R"(
    %F = type { ptr, ptr, ptr }
    declare void @llvm.memcpy.p0.p0.i64(ptr, ptr, i64, i1)
    define private void @trace_dead(ptr %ctx, ptr %f) { ret void }
    define private void @trace_pinned(ptr %ctx, ptr %f) { ret void }
    define private void @trace_section(ptr %ctx, ptr %f) section "keep_fn" {
      ret void
    }
    define private void @trace_ba(ptr %ctx, ptr %f) {
    entry:
      br label %target
    target:
      ret void
    }
    define void @trace_external(ptr %ctx, ptr %f) { ret void }
    @inner_const = private constant { ptr, ptr } { ptr null, ptr @trace_dead }
    @outer_const = private constant { i64, ptr } { i64 0, ptr @inner_const }
    @pinned_const = private constant { ptr, ptr }
      { ptr null, ptr @trace_pinned }, section "keep_sec"
    @md_const = private constant { ptr, ptr } { ptr null, ptr null }
    @shared_const = private constant { ptr, ptr } { ptr null, ptr null }
    @mutable_global = private global { ptr, ptr } { ptr null, ptr null }
    @ba_holder = global ptr blockaddress(@trace_ba, %target)
    declare void @live_const_use(ptr)
    define void @work() { ret void }
    define void @collect(ptr %parent) { ret void }
    define void @caller() {
      %f1 = alloca %F, align 8
      call void @llvm.memcpy.p0.p0.i64(ptr %f1,
        ptr getelementptr ({ i64, ptr }, ptr @outer_const, i32 0, i32 1),
        i64 8, i1 false)
      %r1 = call ptr asm "", "=r,0"(ptr %f1) ")" PONY_ATTR_GC_RECORD R"("
      call void @collect(ptr %r1)
      %f2 = alloca %F, align 8
      call void @llvm.memcpy.p0.p0.i64(ptr %f2, ptr @pinned_const,
        i64 16, i1 false)
      %r2 = call ptr asm "", "=r,0"(ptr %f2) ")" PONY_ATTR_GC_RECORD R"("
      call void @collect(ptr %r2)
      %f3 = alloca %F, align 8
      call void @llvm.memcpy.p0.p0.i64(ptr %f3, ptr @mutable_global,
        i64 16, i1 false)
      %t3 = getelementptr %F, ptr %f3, i32 0, i32 1
      store ptr @trace_external, ptr %t3
      %r3 = call ptr asm "", "=r,0"(ptr %f3) ")" PONY_ATTR_GC_RECORD R"("
      call void @collect(ptr %r3)
      %f4 = alloca %F, align 8
      call void @llvm.memcpy.p0.p0.i64(ptr %f4, ptr @md_const,
        i64 16, i1 false)
      %t4 = getelementptr %F, ptr %f4, i32 0, i32 1
      store ptr @trace_section, ptr %t4
      %p4 = getelementptr %F, ptr %f4, i32 0, i32 2
      store ptr @trace_ba, ptr %p4
      %r4 = call ptr asm "", "=r,0"(ptr %f4) ")" PONY_ATTR_GC_RECORD R"("
      call void @collect(ptr %r4)
      %f5 = alloca %F, align 8
      call void @llvm.memcpy.p0.p0.i64(ptr %f5, ptr @shared_const,
        i64 16, i1 false)
      %r5 = call ptr asm "", "=r,0"(ptr %f5) ")" PONY_ATTR_GC_RECORD R"("
      call void @collect(ptr %r5)
      call void @live_const_use(ptr @shared_const)
      ret void
    }
    !keep = !{!1}
    !1 = !{ptr @md_const}
  )"));
  auto* caller = module->getFunction("caller");
  ASSERT_NE(nullptr, caller);
  bool saw_const_expr_memcpy = false;
  for(auto& inst : caller->getEntryBlock())
  {
    if(auto* mti = llvm::dyn_cast<llvm::MemTransferInst>(&inst))
    {
      if(llvm::isa<llvm::ConstantExpr>(mti->getRawSource()))
        saw_const_expr_memcpy = true;
    }
  }
  ASSERT_TRUE(saw_const_expr_memcpy);
  llvm::ModuleAnalysisManager analyses;
  pony::OptimizeGcCalls(false).run(*module, analyses);
  ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_EQ(nullptr, module->getNamedGlobal("outer_const"));
  EXPECT_EQ(nullptr, module->getNamedGlobal("inner_const"));
  EXPECT_EQ(nullptr, module->getFunction("trace_dead"));
  EXPECT_NE(nullptr, module->getNamedGlobal("pinned_const"));
  EXPECT_NE(nullptr, module->getFunction("trace_pinned"));
  EXPECT_NE(nullptr, module->getNamedGlobal("md_const"));
  EXPECT_NE(nullptr, module->getNamedGlobal("shared_const"));
  EXPECT_NE(nullptr, module->getNamedGlobal("mutable_global"));
  EXPECT_NE(nullptr, module->getFunction("trace_external"));
  EXPECT_NE(nullptr, module->getFunction("trace_section"));
  EXPECT_NE(nullptr, module->getFunction("trace_ba"));
  for(auto& inst : caller->getEntryBlock())
  {
    EXPECT_FALSE(llvm::isa<llvm::AllocaInst>(&inst));
    EXPECT_FALSE(llvm::isa<llvm::MemIntrinsic>(&inst));
  }
}

TEST_F(GcCalls, DeadFrameCleanupRemovesChainedMergeFunctionsThunks)
{
  ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
    %F = type { ptr, ptr }
    @trace_const = private constant i64 42
    declare void @sink(ptr)
    define private void @trace_target(ptr %ctx, ptr %f) {
      call void @sink(ptr @trace_const)
      ret void
    }
    define private void @trace_thunk(ptr %ctx, ptr %f) {
      tail call void @trace_target(ptr %ctx, ptr %f)
      ret void
    }
    define void @work() { ret void }
    define void @collect(ptr %parent) { ret void }
    define void @caller() {
      %frame = alloca %F, align 8
      %t = getelementptr %F, ptr %frame, i32 0, i32 1
      store ptr null, ptr %frame
      store ptr @trace_thunk, ptr %t
      %rec = call ptr asm "", "=r,0"(ptr %frame) ")" PONY_ATTR_GC_RECORD R"("
      call void @collect(ptr %rec)
      ret void
    }
  )", false));
  EXPECT_EQ(nullptr, module->getFunction("trace_thunk"));
  EXPECT_EQ(nullptr, module->getFunction("trace_target"));
  EXPECT_EQ(nullptr, module->getNamedGlobal("trace_const"));
}

TEST_F(GcCalls, DeadFrameCleanupKeepsTraceFunctionStillUsedByLiveFrame)
{
  ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
    %F = type { ptr, ptr }
    declare void @other_collect(ptr)
    define private void @trace(ptr %ctx, ptr %f) { ret void }
    define void @work() { ret void }
    define void @collect(ptr %parent) { ret void }
    define void @caller() {
      %dead = alloca %F, align 8
      %dt = getelementptr %F, ptr %dead, i32 0, i32 1
      store ptr null, ptr %dead
      store ptr @trace, ptr %dt
      %drec = call ptr asm "", "=r,0"(ptr %dead) ")" PONY_ATTR_GC_RECORD R"("
      call void @collect(ptr %drec)
      %live = alloca %F, align 8
      %lt = getelementptr %F, ptr %live, i32 0, i32 1
      store ptr null, ptr %live
      store ptr @trace, ptr %lt
      %lrec = call ptr asm "", "=r,0"(ptr %live) ")" PONY_ATTR_GC_RECORD R"("
      call void @other_collect(ptr %lrec)
      ret void
    }
  )", false));
  EXPECT_NE(nullptr, module->getFunction("trace"));
  unsigned allocas = 0;
  for(auto& inst : module->getFunction("caller")->getEntryBlock())
    allocas += llvm::isa<llvm::AllocaInst>(&inst);
  EXPECT_EQ(1u, allocas);
}

TEST_F(GcCalls, DeadFrameCleanupErasesCyclicGcRecordAndLinkedSelectFrames)
{
  ASSERT_NO_FATAL_FAILURE(parse(R"(
    %F = type { ptr, ptr }
    define private void @trace_cyc(ptr %ctx, ptr %f) { ret void }
    define private void @trace_link(ptr %ctx, ptr %f) { ret void }
    define void @work() { ret void }
    define void @collect(ptr %parent) { ret void }
    define void @caller(i1 %cond) {
    entry:
      %f = alloca %F, align 8
      %t = getelementptr %F, ptr %f, i32 0, i32 1
      store ptr null, ptr %f
      store ptr @trace_cyc, ptr %t
      %rec0 = call ptr asm "", "=r,0"(ptr %f) ")" PONY_ATTR_GC_RECORD R"("
      %rec1 = call ptr asm "", "=r,0"(ptr %rec0) ")" PONY_ATTR_GC_RECORD R"("
      %outer = alloca %F, align 8
      %inner = alloca %F, align 8
      store ptr null, ptr %outer
      store ptr %outer, ptr %inner
      %sel = select i1 %cond, ptr %outer, ptr %inner
      %ts = getelementptr %F, ptr %sel, i32 0, i32 1
      store ptr @trace_link, ptr %ts
      call void @collect(ptr %sel)
      br label %loop
    loop:
      %cur = phi ptr [ %rec1, %entry ], [ %next, %loop ]
      %next = select i1 %cond, ptr %cur, ptr poison
      br i1 %cond, label %loop, label %exit
    exit:
      ret void
    }
  )"));
  llvm::ModuleAnalysisManager analyses;
  pony::OptimizeGcCalls(false).run(*module, analyses);
  ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_EQ(nullptr, module->getFunction("trace_cyc"));
  EXPECT_EQ(nullptr, module->getFunction("trace_link"));
  auto* caller = module->getFunction("caller");
  ASSERT_NE(nullptr, caller);
  for(auto& bb : *caller)
  {
    for(auto& inst : bb)
    {
      EXPECT_FALSE(llvm::isa<llvm::AllocaInst>(&inst));
      EXPECT_FALSE(llvm::isa<llvm::StoreInst>(&inst));
      EXPECT_FALSE(llvm::isa<llvm::PHINode>(&inst));
      EXPECT_FALSE(llvm::isa<llvm::SelectInst>(&inst));
      if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
        EXPECT_FALSE(call->isInlineAsm());
    }
  }
}

TEST_F(GcCalls, DeadFrameCleanupHandlesLateUnusedBorrowAndRequeuesRejected)
{
  ASSERT_NO_FATAL_FAILURE(parse(
    "%F = type { ptr, ptr }\n"
    "define private void @trace_a(ptr %ctx, ptr %f) { ret void }\n"
    "define private void @trace_b(ptr %ctx, ptr %f) { ret void }\n"
    "define void @work() { ret void }\n"
    "define void @collect(ptr %parent) { ret void }\n"
    "define void @caller(i1 %c, ptr %slot) {\n"
    "  %f = alloca %F, align 8\n"
    "  %t = getelementptr %F, ptr %f, i32 0, i32 1\n"
    "  %tr = select i1 %c, ptr @trace_a, ptr @trace_b\n"
    "  store ptr null, ptr %f\n"
    "  store ptr %tr, ptr %t\n"
    "  %dead_root = load ptr, ptr %slot\n"
    "  %unused_borrow = call ptr asm sideeffect \"\", \"=r,0\"("
      "ptr %dead_root) \"" PONY_ATTR_GC_BORROW "\"\n"
    "  %unused_frame_borrow = call ptr asm sideeffect \"\", \"=r,0\"("
      "ptr %f) \"" PONY_ATTR_GC_BORROW "\"\n"
    "  ret void\n"
    "}\n"
    "!llvm.module.flags = !{!1}\n"
    "!1 = !{i32 7, !\"" PONY_MODULE_FLAG_MIDBEHAVIOR_GC "\", i32 1}\n"));
  llvm::ModuleAnalysisManager analyses;
  pony::OptimizeGcCalls(false).run(*module, analyses);
  ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_EQ(nullptr, module->getFunction("trace_a"));
  EXPECT_EQ(nullptr, module->getFunction("trace_b"));
  for(auto& inst : module->getFunction("caller")->getEntryBlock())
  {
    EXPECT_FALSE(llvm::isa<llvm::AllocaInst>(&inst));
    EXPECT_FALSE(llvm::isa<llvm::LoadInst>(&inst));
    EXPECT_FALSE(llvm::isa<llvm::SelectInst>(&inst));
    if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
      EXPECT_FALSE(call->isInlineAsm());
  }

  for(bool outer_first : {true, false})
  {
    SCOPED_TRACE(outer_first ? "outer_first" : "inner_first");
    std::string calls = outer_first ?
      "  call void @collect(ptr %outer)\n"
      "  call void @collect(ptr %inner)\n" :
      "  call void @collect(ptr %inner)\n"
      "  call void @collect(ptr %outer)\n";
    ASSERT_NO_FATAL_FAILURE(optimize_module(
      "%F = type { i64, ptr }\n"
      "define private void @trace_o(ptr %ctx, ptr %f) { ret void }\n"
      "define private void @trace_i(ptr %ctx, ptr %f) { ret void }\n"
      "define void @work() { ret void }\n"
      "define void @collect(ptr %parent) { ret void }\n"
      "define void @caller() {\n"
      "  %outer = alloca %F, align 8\n"
      "  %to = getelementptr %F, ptr %outer, i32 0, i32 1\n"
      "  store i64 0, ptr %outer\n"
      "  store ptr @trace_o, ptr %to\n"
      "  %inner = alloca %F, align 8\n"
      "  %ti = getelementptr %F, ptr %inner, i32 0, i32 1\n"
      "  %oi = ptrtoint ptr %outer to i64\n"
      "  store i64 %oi, ptr %inner\n"
      "  store ptr @trace_i, ptr %ti\n" +
      calls +
      "  ret void\n"
      "}\n", false));
    EXPECT_EQ(nullptr, module->getFunction("trace_o"));
    EXPECT_EQ(nullptr, module->getFunction("trace_i"));
    for(auto& inst : module->getFunction("caller")->getEntryBlock())
      EXPECT_FALSE(llvm::isa<llvm::AllocaInst>(&inst));
  }
}

TEST_F(GcCalls, DeadFrameCleanupRespectsModuleBoundaryAndBundledCalls)
{
  ASSERT_NO_FATAL_FAILURE(parse(
    "%F = type { ptr, ptr }\n"
    "define void @work() { ret void }\n"
    "define void @collect(ptr %parent) { ret void }\n"
    "define void @caller(ptr %p) {\n"
    "  %f1 = alloca %F, align 8\n"
    "  store ptr null, ptr %f1\n"
    "  %brec = call ptr asm \"\", \"=r,0\"(ptr %f1) \""
      PONY_ATTR_GC_RECORD "\" [ \"deopt\"() ]\n"
    "  call void @collect(ptr %brec)\n"
    "  %bborrow = call ptr asm sideeffect \"\", \"=r,0\"(ptr %p) "
      "\"" PONY_ATTR_GC_BORROW "\" [ \"deopt\"() ]\n"
    "  ret void\n"
    "}\n"
    "!llvm.module.flags = !{!1}\n"
    "!1 = !{i32 7, !\"" PONY_MODULE_FLAG_MIDBEHAVIOR_GC "\", i32 1}\n"));
  llvm::SMDiagnostic err;
  auto other = llvm::parseAssemblyString(R"(
    %F = type { ptr, ptr }
    define void @other_caller() {
      %f = alloca %F, align 8
      store ptr null, ptr %f
      %rec = call ptr asm "", "=r,0"(ptr %f) ")" PONY_ATTR_GC_RECORD R"("
      ret void
    }
  )", err, ctx);
  ASSERT_NE(nullptr, other);

  llvm::ModuleAnalysisManager analyses;
  pony::OptimizeGcCalls(false).run(*module, analyses);
  ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  ASSERT_FALSE(llvm::verifyModule(*other, &llvm::errs()));

  unsigned asms = 0;
  unsigned allocas = 0;
  for(auto& inst : module->getFunction("caller")->getEntryBlock())
  {
    allocas += llvm::isa<llvm::AllocaInst>(&inst);
    if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
    {
      EXPECT_FALSE(pony::isGcRecord(*call));
      asms += call->isInlineAsm();
    }
  }
  EXPECT_EQ(1u, allocas);
  EXPECT_EQ(2u, asms);

  unsigned other_asms = 0;
  unsigned other_allocas = 0;
  for(auto& inst : other->getFunction("other_caller")->getEntryBlock())
  {
    other_allocas += llvm::isa<llvm::AllocaInst>(&inst);
    if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
      other_asms += call->isInlineAsm();
  }
  EXPECT_EQ(1u, other_allocas);
  EXPECT_EQ(1u, other_asms);
}

TEST_F(GcCalls, DeadFrameCleanupHandlesMixedParentCyclesWritesAndConstFrames)
{
  ASSERT_NO_FATAL_FAILURE(parse(R"(
    %F = type { ptr, ptr }
    declare void @other_collect(ptr)
    define private void @trace_cyc(ptr %ctx, ptr %f) { ret void }
    define private void @trace_const(ptr %ctx, ptr %f) { ret void }
    define private void @trace_live(ptr %ctx, ptr %f) { ret void }
    define private void @trace_written(ptr %ctx, ptr %f) { ret void }
    @const_frame = private constant %F { ptr null, ptr @trace_const }
    define void @work() { ret void }
    define void @collect(ptr %parent) { ret void }
    define void @caller(i1 %cond, ptr %parent) {
    entry:
      %fcyc = alloca %F, align 8
      %tcyc = getelementptr %F, ptr %fcyc, i32 0, i32 1
      store ptr null, ptr %fcyc
      store ptr @trace_cyc, ptr %tcyc
      %rcyc = call ptr asm "", "=r,0"(ptr %fcyc) ")" PONY_ATTR_GC_RECORD R"("
      %flive = alloca %F, align 8
      %tlive = getelementptr %F, ptr %flive, i32 0, i32 1
      store ptr null, ptr %flive
      store ptr @trace_live, ptr %tlive
      call void @other_collect(ptr %flive)
      %fwr = alloca %F, align 8
      %twr = getelementptr %F, ptr %fwr, i32 0, i32 1
      store ptr null, ptr %fwr
      store ptr @trace_written, ptr %twr
      %rwr = call ptr asm "", "=r,0"(ptr %fwr) ")" PONY_ATTR_GC_RECORD R"("
      call void @collect(ptr @const_frame)
      br i1 %cond, label %then, label %else
    then:
      %rlive = call ptr asm "", "=r,0"(ptr %flive) ")" PONY_ATTR_GC_RECORD R"("
      br label %join
    else:
      br label %join
    join:
      %unused_phi = phi ptr [ %rlive, %then ], [ %parent, %else ]
      %wr_phi = phi ptr [ %rwr, %then ], [ %parent, %else ]
      %wr_gep = getelementptr %F, ptr %wr_phi, i32 0, i32 1
      store ptr null, ptr %wr_gep
      br label %loop
    loop:
      %cur = phi ptr [ %parent, %join ], [ %next, %loop ]
      %next = select i1 %cond, ptr %rcyc, ptr %cur
      call void @collect(ptr %next)
      br i1 %cond, label %loop, label %exit
    exit:
      ret void
    }
  )"));
  llvm::ModuleAnalysisManager analyses;
  pony::OptimizeGcCalls(false).run(*module, analyses);
  ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_EQ(nullptr, module->getFunction("trace_cyc"));
  EXPECT_EQ(nullptr, module->getFunction("trace_const"));
  EXPECT_EQ(nullptr, module->getNamedGlobal("const_frame"));
  EXPECT_NE(nullptr, module->getFunction("trace_live"));
  EXPECT_NE(nullptr, module->getFunction("trace_written"));
  auto* caller = module->getFunction("caller");
  ASSERT_NE(nullptr, caller);
  unsigned allocas = 0;
  unsigned phis = 0;
  unsigned records = 0;
  for(auto& bb : *caller)
  {
    for(auto& inst : bb)
    {
      allocas += llvm::isa<llvm::AllocaInst>(&inst);
      phis += llvm::isa<llvm::PHINode>(&inst);
      if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
        records += pony::isGcRecord(*call);
    }
  }
  EXPECT_EQ(2u, allocas);
  EXPECT_EQ(1u, phis);
  EXPECT_EQ(1u, records);
}

TEST_F(GcCalls, CanAllocateFollowsMergeFunctionsThunksAndMergedCalls)
{
  struct MergeCase
  {
    const char* name;
    const char* datalayout;
    const char* defs;
    bool expect_redirect;
  };
  const MergeCase cases[] = {
    {"isomorphic_struct_rauw",
      "target datalayout = \"p:64:64\"\n",
      "%tA = type { [2 x ptr], <2 x i64> }\n"
      "%tB = type { [2 x i64], <2 x ptr> }\n"
      "define fastcc %tB @survivor(ptr %p) { ret %tB zeroinitializer }\n"
      "define fastcc %tA @work(ptr %p) {\n"
      "  %r = tail call fastcc %tA @survivor(ptr %p)\n"
      "  ret %tA %r\n"
      "}\n"
      "define fastcc %tA @collect(ptr %p, ptr %parent) {\n"
      "  %poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  %r = call fastcc %tA @work(ptr %p)\n"
      "  ret %tA %r\n"
      "}\n"
      "define fastcc %tA @caller(ptr %p) {\n"
      "  %r = call fastcc %tA @collect(ptr %p, ptr null)\n"
      "  ret %tA %r\n"
      "}\n", true},
    {"ptr_int_64_rauw",
      "target datalayout = \"p:64:64\"\n",
      "define fastcc i64 @survivor(i64 %x) { ret i64 %x }\n"
      "define fastcc ptr @work(ptr %p) {\n"
      "  %r = tail call fastcc ptr @survivor(ptr %p)\n"
      "  ret ptr %r\n"
      "}\n"
      "define fastcc ptr @collect(ptr %p, ptr %parent) {\n"
      "  %poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  ret ptr %p\n"
      "}\n"
      "define fastcc ptr @caller(ptr %p) {\n"
      "  %r = call fastcc ptr @collect(ptr %p, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", true},
    {"ptr_int_32_rauw",
      "target datalayout = \"p:32:32\"\n",
      "define fastcc i32 @survivor(i32 %x) { ret i32 %x }\n"
      "define fastcc ptr @work(ptr %p) {\n"
      "  %r = tail call fastcc ptr @survivor(ptr %p)\n"
      "  ret ptr %r\n"
      "}\n"
      "define fastcc ptr @collect(ptr %p, ptr %parent) {\n"
      "  %poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  ret ptr %p\n"
      "}\n"
      "define fastcc ptr @caller(ptr %p) {\n"
      "  %r = call fastcc ptr @collect(ptr %p, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", true},
    {"write_thunk_inttoptr",
      "target datalayout = \"p:64:64\"\n",
      "define fastcc i64 @survivor(i64 %x) { ret i64 %x }\n"
      "define fastcc ptr @work(ptr %p) {\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  %r = tail call fastcc i64 @survivor(i64 %i)\n"
      "  %q = inttoptr i64 %r to ptr\n"
      "  ret ptr %q\n"
      "}\n"
      "define fastcc ptr @collect(ptr %p, ptr %parent) {\n"
      "  %poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  ret ptr %p\n"
      "}\n"
      "define fastcc ptr @caller(ptr %p) {\n"
      "  %r = call fastcc ptr @collect(ptr %p, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", true},
    {"direct_caller_merged_helper",
      "target datalayout = \"p:64:64\"\n",
      "%tA = type { i64, i64 }\n"
      "%tB = type { i64, i64 }\n"
      "define fastcc %tB @survivor(i64 %n) {\n"
      "  %a = insertvalue %tB poison, i64 %n, 0\n"
      "  %b = insertvalue %tB %a, i64 1, 1\n"
      "  ret %tB %b\n"
      "}\n"
      "define fastcc i64 @work(i64 %n) {\n"
      "  %r = call fastcc %tA @survivor(i64 %n)\n"
      "  %v = extractvalue %tA %r, 0\n"
      "  ret i64 %v\n"
      "}\n"
      "define fastcc i64 @collect(i64 %n, ptr %parent) {\n"
      "  %poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  ret i64 %n\n"
      "}\n"
      "define fastcc i64 @caller(i64 %n) {\n"
      "  %r = call fastcc i64 @collect(i64 %n, ptr null)\n"
      "  ret i64 %r\n"
      "}\n", true},
    {"allocating_survivor",
      "target datalayout = \"p:64:64\"\n",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "define fastcc i64 @survivor(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  ret i64 %i\n"
      "}\n"
      "define fastcc ptr @work(ptr %ctx) {\n"
      "  %r = tail call fastcc ptr @survivor(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define fastcc ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  ret ptr %ctx\n"
      "}\n"
      "define fastcc ptr @caller(ptr %ctx) {\n"
      "  %r = call fastcc ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"indirect_call",
      "target datalayout = \"p:64:64\"\n",
      "define fastcc ptr @work(ptr %fn) {\n"
      "  %r = call fastcc ptr %fn()\n"
      "  ret ptr %r\n"
      "}\n"
      "define fastcc ptr @collect(ptr %fn, ptr %parent) {\n"
      "  %poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  ret ptr %fn\n"
      "}\n"
      "define fastcc ptr @caller(ptr %fn) {\n"
      "  %r = call fastcc ptr @collect(ptr %fn, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"mismatched_decl",
      "target datalayout = \"p:64:64\"\n",
      "%tA = type { i64 }\n"
      "%tB = type { i64 }\n"
      "declare fastcc %tB @survivor()\n"
      "define fastcc %tA @work() {\n"
      "  %r = call fastcc %tA @survivor()\n"
      "  ret %tA %r\n"
      "}\n"
      "define fastcc %tA @collect(ptr %parent) {\n"
      "  %poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  ret %tA zeroinitializer\n"
      "}\n"
      "define fastcc %tA @caller() {\n"
      "  %r = call fastcc %tA @collect(ptr null)\n"
      "  ret %tA %r\n"
      "}\n", false},
    {"i8_vs_ptr",
      "target datalayout = \"p:64:64\"\n",
      "define fastcc i8 @survivor() { ret i8 0 }\n"
      "define fastcc ptr @work() {\n"
      "  %r = call fastcc ptr @survivor()\n"
      "  ret ptr %r\n"
      "}\n"
      "define fastcc ptr @collect(ptr %parent) {\n"
      "  %poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  ret ptr null\n"
      "}\n"
      "define fastcc ptr @caller() {\n"
      "  %r = call fastcc ptr @collect(ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"i64_vs_double",
      "target datalayout = \"p:64:64\"\n",
      "define fastcc double @survivor() { ret double 0.0 }\n"
      "define fastcc i64 @work() {\n"
      "  %r = call fastcc i64 @survivor()\n"
      "  ret i64 %r\n"
      "}\n"
      "define fastcc i64 @collect(ptr %parent) {\n"
      "  %poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  ret i64 0\n"
      "}\n"
      "define fastcc i64 @caller() {\n"
      "  %r = call fastcc i64 @collect(ptr null)\n"
      "  ret i64 %r\n"
      "}\n", false},
    {"addrspace1_ptr_vs_i64",
      "target datalayout = \"p:64:64\"\n",
      "define fastcc i64 @survivor() { ret i64 0 }\n"
      "define fastcc ptr addrspace(1) @work() {\n"
      "  %r = call fastcc ptr addrspace(1) @survivor()\n"
      "  ret ptr addrspace(1) %r\n"
      "}\n"
      "define fastcc ptr addrspace(1) @collect(ptr %parent) {\n"
      "  %poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  ret ptr addrspace(1) null\n"
      "}\n"
      "define fastcc ptr addrspace(1) @caller() {\n"
      "  %r = call fastcc ptr addrspace(1) @collect(ptr null)\n"
      "  ret ptr addrspace(1) %r\n"
      "}\n", false},
    {"packed_vs_unpacked_struct",
      "target datalayout = \"p:64:64\"\n",
      "%tA = type <{ i64, i64 }>\n"
      "%tB = type { i64, i64 }\n"
      "define fastcc %tB @survivor() { ret %tB zeroinitializer }\n"
      "define fastcc %tA @work() {\n"
      "  %r = call fastcc %tA @survivor()\n"
      "  ret %tA %r\n"
      "}\n"
      "define fastcc %tA @collect(ptr %parent) {\n"
      "  %poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  ret %tA zeroinitializer\n"
      "}\n"
      "define fastcc %tA @caller() {\n"
      "  %r = call fastcc %tA @collect(ptr null)\n"
      "  ret %tA %r\n"
      "}\n", false},
    {"wrong_arity",
      "target datalayout = \"p:64:64\"\n",
      "define fastcc i64 @survivor(i64 %a, i64 %b) { ret i64 %a }\n"
      "define fastcc i64 @work(i64 %a) {\n"
      "  %r = call fastcc i64 @survivor(i64 %a)\n"
      "  ret i64 %r\n"
      "}\n"
      "define fastcc i64 @collect(i64 %a, ptr %parent) {\n"
      "  %poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  ret i64 %a\n"
      "}\n"
      "define fastcc i64 @caller(i64 %a) {\n"
      "  %r = call fastcc i64 @collect(i64 %a, ptr null)\n"
      "  ret i64 %r\n"
      "}\n", false},
    {"wrong_cc",
      "target datalayout = \"p:64:64\"\n",
      "define i64 @survivor() { ret i64 0 }\n"
      "define fastcc ptr @work() {\n"
      "  %r = call fastcc ptr @survivor()\n"
      "  ret ptr %r\n"
      "}\n"
      "define fastcc ptr @collect(ptr %parent) {\n"
      "  %poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  ret ptr null\n"
      "}\n"
      "define fastcc ptr @caller() {\n"
      "  %r = call fastcc ptr @collect(ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"vararg",
      "target datalayout = \"p:64:64\"\n",
      "define i64 @survivor(i64 %a, ...) { ret i64 %a }\n"
      "define ptr @work(ptr %a) {\n"
      "  %r = call ptr (ptr, ...) @survivor(ptr %a)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @collect(ptr %a, ptr %parent) {\n"
      "  %poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  ret ptr %a\n"
      "}\n"
      "define ptr @caller(ptr %a) {\n"
      "  %r = call ptr @collect(ptr %a, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"arg_type_mismatch",
      "target datalayout = \"p:64:64\"\n",
      "define fastcc i64 @survivor(double %x) { ret i64 0 }\n"
      "define fastcc i64 @work(i64 %x) {\n"
      "  %r = call fastcc i64 @survivor(i64 %x)\n"
      "  ret i64 %r\n"
      "}\n"
      "define fastcc i64 @collect(i64 %x, ptr %parent) {\n"
      "  %poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  ret i64 %x\n"
      "}\n"
      "define fastcc i64 @caller(i64 %x) {\n"
      "  %r = call fastcc i64 @collect(i64 %x, ptr null)\n"
      "  ret i64 %r\n"
      "}\n", false},
    {"weak_merged_survivor",
      "target datalayout = \"p:64:64\"\n",
      "define weak fastcc i64 @survivor(i64 %x) { ret i64 %x }\n"
      "define fastcc ptr @work(ptr %p) {\n"
      "  %r = tail call fastcc ptr @survivor(ptr %p)\n"
      "  ret ptr %r\n"
      "}\n"
      "define fastcc ptr @collect(ptr %p, ptr %parent) {\n"
      "  %poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  ret ptr %p\n"
      "}\n"
      "define fastcc ptr @caller(ptr %p) {\n"
      "  %r = call fastcc ptr @collect(ptr %p, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"struct_field_count_mismatch",
      "target datalayout = \"p:64:64\"\n",
      "%tA = type { i64 }\n"
      "%tB = type { i64, i64 }\n"
      "define fastcc %tB @survivor() { ret %tB zeroinitializer }\n"
      "define fastcc %tA @work() {\n"
      "  %r = call fastcc %tA @survivor()\n"
      "  ret %tA %r\n"
      "}\n"
      "define fastcc %tA @collect(ptr %parent) {\n"
      "  %poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  ret %tA zeroinitializer\n"
      "}\n"
      "define fastcc %tA @caller() {\n"
      "  %r = call fastcc %tA @collect(ptr null)\n"
      "  ret %tA %r\n"
      "}\n", false},
    {"array_length_mismatch",
      "target datalayout = \"p:64:64\"\n",
      "define fastcc [2 x i64] @survivor() { ret [2 x i64] zeroinitializer }\n"
      "define fastcc [3 x i64] @work() {\n"
      "  %r = call fastcc [3 x i64] @survivor()\n"
      "  ret [3 x i64] %r\n"
      "}\n"
      "define fastcc [3 x i64] @collect(ptr %parent) {\n"
      "  %poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  ret [3 x i64] zeroinitializer\n"
      "}\n"
      "define fastcc [3 x i64] @caller() {\n"
      "  %r = call fastcc [3 x i64] @collect(ptr null)\n"
      "  ret [3 x i64] %r\n"
      "}\n", false},
    {"vector_count_mismatch",
      "target datalayout = \"p:64:64\"\n",
      "define fastcc <2 x i64> @survivor() { ret <2 x i64> zeroinitializer }\n"
      "define fastcc <4 x i64> @work() {\n"
      "  %r = call fastcc <4 x i64> @survivor()\n"
      "  ret <4 x i64> %r\n"
      "}\n"
      "define fastcc <4 x i64> @collect(ptr %parent) {\n"
      "  %poll = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  ret <4 x i64> zeroinitializer\n"
      "}\n"
      "define fastcc <4 x i64> @caller() {\n"
      "  %r = call fastcc <4 x i64> @collect(ptr null)\n"
      "  ret <4 x i64> %r\n"
      "}\n", false},
  };
  for(bool early : {false, true})
  {
    for(const MergeCase& c : cases)
    {
      SCOPED_TRACE(c.name);
      SCOPED_TRACE(early ? "early" : "late");
      ASSERT_NO_FATAL_FAILURE(optimize_module(
        std::string(c.datalayout) +
        "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n" + c.defs, early));
      EXPECT_EQ(module->getFunction(c.expect_redirect ? "work" : "collect"),
        callee_of_caller());
    }
  }
}

TEST_F(GcCalls, OptimizePairHandlesCollectingUsedAsCalleeAndArg)
{
  for(bool early : {false, true})
  {
    SCOPED_TRACE(early ? "early" : "late");
    ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
      define ptr @work(ptr %p) { ret ptr %p }
      define ptr @collect(ptr %p, ptr %parent) { ret ptr %p }
      define ptr @caller() {
        %r = call ptr @collect(ptr @collect, ptr null)
        ret ptr %r
      }
    )", early));
    EXPECT_EQ(module->getFunction("work"), callee_of_caller());
    auto* caller = module->getFunction("caller");
    ASSERT_NE(nullptr, caller);
    auto* call = llvm::dyn_cast<llvm::CallInst>(
      &caller->getEntryBlock().front());
    ASSERT_NE(nullptr, call);
    EXPECT_EQ(module->getFunction("collect"), call->getArgOperand(0));
  }
}

TEST_F(GcCalls, UnusedParamForwardedThroughMergeFunctionsThunkRedirects)
{
  ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
    target datalayout = "p:64:64"
    %tA = type { i64, i64 }
    %tB = type { i64, i64 }
    define fastcc %tB @survivor(ptr noundef dereferenceable(8) %this, i64 %n)
      !dbg !10 {
      call void @llvm.dbg.value(metadata ptr %this, metadata !11,
        metadata !DIExpression()), !dbg !12
      %a = insertvalue %tB poison, i64 %n, 0
      %b = insertvalue %tB %a, i64 3, 1
      ret %tB %b
    }
    define fastcc %tA @work(ptr noundef dereferenceable(8) %this, i64 %n)
      !dbg !20 {
      call void @llvm.dbg.value(metadata ptr %this, metadata !21,
        metadata !DIExpression()), !dbg !22
      %r = tail call fastcc %tA @survivor(
        ptr noundef dereferenceable(8) %this, i64 %n)
      ret %tA %r
    }
    define fastcc %tA @collect(ptr %this, i64 %n, ptr %parent) {
      %a = insertvalue %tA poison, i64 %n, 0
      %b = insertvalue %tA %a, i64 3, 1
      ret %tA %b
    }
    define fastcc %tA @caller(i64 %n) {
      %r = call fastcc %tA @collect(ptr poison, i64 %n, ptr null)
      ret %tA %r
    }
    declare void @llvm.dbg.value(metadata, metadata, metadata)
    !llvm.dbg.cu = !{!2}
    !llvm.module.flags = !{!5}
    !2 = distinct !DICompileUnit(language: DW_LANG_C, file: !3,
      emissionKind: FullDebug)
    !3 = !DIFile(filename: "t.pony", directory: "")
    !5 = !{i32 2, !"Debug Info Version", i32 3}
    !10 = distinct !DISubprogram(name: "survivor", scope: !3, file: !3,
      type: !14, unit: !2, spFlags: DISPFlagDefinition)
    !14 = !DISubroutineType(types: !{})
    !11 = !DILocalVariable(name: "this", arg: 1, scope: !10, file: !3,
      type: !13)
    !13 = !DIBasicType(name: "ptr", size: 64, encoding: DW_ATE_address)
    !12 = !DILocation(line: 1, scope: !10)
    !20 = distinct !DISubprogram(name: "work", scope: !3, file: !3,
      type: !14, unit: !2, spFlags: DISPFlagDefinition)
    !21 = !DILocalVariable(name: "this", arg: 1, scope: !20, file: !3,
      type: !13)
    !22 = !DILocation(line: 2, scope: !20)
  )", true));
  auto* work = module->getFunction("work");
  auto* survivor = module->getFunction("survivor");
  ASSERT_NE(nullptr, work);
  ASSERT_NE(nullptr, survivor);
  EXPECT_EQ(work, callee_of_caller());
  EXPECT_FALSE(work->hasParamAttribute(0, llvm::Attribute::NoUndef));
  EXPECT_FALSE(work->hasParamAttribute(0, llvm::Attribute::Dereferenceable));
  auto* fwd = llvm::dyn_cast<llvm::CallInst>(&work->getEntryBlock().front());
  ASSERT_NE(nullptr, fwd);
  EXPECT_EQ(work->getArg(0), fwd->getArgOperand(0));
  EXPECT_FALSE(work->getArg(0)->isUsedByMetadata());
  EXPECT_FALSE(fwd->getAttributes().hasParamAttr(0, llvm::Attribute::NoUndef));
  EXPECT_FALSE(
    fwd->getAttributes().hasParamAttr(0, llvm::Attribute::Dereferenceable));
  EXPECT_FALSE(survivor->hasParamAttribute(0, llvm::Attribute::NoUndef));
  EXPECT_FALSE(
    survivor->hasParamAttribute(0, llvm::Attribute::Dereferenceable));
  EXPECT_FALSE(survivor->getArg(0)->isUsedByMetadata());

  ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
    target datalayout = "p:64:64"
    define fastcc i64 @survivor(i64 noundef %a, i64 %n) {
      %done = icmp eq i64 %n, 0
      br i1 %done, label %out, label %rec
    rec:
      %next = sub i64 %n, 1
      %r = call fastcc i64 @survivor(i64 noundef %a, i64 %next)
      ret i64 %r
    out:
      ret i64 %n
    }
    define fastcc i64 @work(ptr noundef %this, i64 %n) {
      %i = ptrtoint ptr %this to i64
      %r = tail call fastcc i64 @survivor(i64 noundef %i, i64 %n)
      ret i64 %r
    }
    define fastcc i64 @collect(ptr %this, i64 %n, ptr %parent) { ret i64 %n }
    define fastcc i64 @caller(ptr %p, i64 %n) {
      %r = call fastcc i64 @collect(ptr %p, i64 %n, ptr null)
      ret i64 %r
    }
  )", true));
  work = module->getFunction("work");
  survivor = module->getFunction("survivor");
  EXPECT_EQ(work, callee_of_caller());
  EXPECT_FALSE(work->hasParamAttribute(0, llvm::Attribute::NoUndef));
  EXPECT_FALSE(survivor->hasParamAttribute(0, llvm::Attribute::NoUndef));
  llvm::CallInst* work_fwd = nullptr;
  for(auto& inst : work->getEntryBlock())
    if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
      work_fwd = call;
  ASSERT_NE(nullptr, work_fwd);
  EXPECT_FALSE(
    work_fwd->getAttributes().hasParamAttr(0, llvm::Attribute::NoUndef));
  llvm::CallInst* rec_call = nullptr;
  for(auto& bb : *survivor)
    for(auto& inst : bb)
      if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
        rec_call = call;
  ASSERT_NE(nullptr, rec_call);
  EXPECT_FALSE(
    rec_call->getAttributes().hasParamAttr(0, llvm::Attribute::NoUndef));

  struct RejectCase
  {
    const char* name;
    const char* defs;
  };
  const RejectCase rejects[] = {
    {"survivor_reads_param",
      "define fastcc i64 @survivor(ptr noundef %this, i64 %n) {\n"
      "  %v = load i64, ptr %this\n"
      "  %r = add i64 %v, %n\n"
      "  ret i64 %r\n"
      "}\n"
      "define fastcc i64 @work(ptr noundef %this, i64 %n) {\n"
      "  %r = tail call fastcc i64 @survivor(ptr noundef %this, i64 %n)\n"
      "  ret i64 %r\n"
      "}\n"
      "define fastcc i64 @collect(ptr %this, i64 %n, ptr %parent) {\n"
      "  ret i64 %n\n"
      "}\n"
      "define fastcc i64 @caller(ptr %p, i64 %n) {\n"
      "  %r = call fastcc i64 @collect(ptr %p, i64 %n, ptr null)\n"
      "  ret i64 %r\n"
      "}\n"},
    {"byval_forwarded_param",
      "define fastcc i64 @survivor(ptr byval(i64) %this, i64 %n) {\n"
      "  ret i64 %n\n"
      "}\n"
      "define fastcc i64 @work(ptr noundef %this, i64 %n) {\n"
      "  %r = tail call fastcc i64 @survivor(ptr byval(i64) %this, i64 %n)\n"
      "  ret i64 %r\n"
      "}\n"
      "define fastcc i64 @collect(ptr %this, i64 %n, ptr %parent) {\n"
      "  ret i64 %n\n"
      "}\n"
      "define fastcc i64 @caller(ptr %p, i64 %n) {\n"
      "  %r = call fastcc i64 @collect(ptr %p, i64 %n, ptr null)\n"
      "  ret i64 %r\n"
      "}\n"},
    {"byref_forwarded_param",
      "define fastcc i64 @survivor(ptr byref(i64) %this, i64 %n) {\n"
      "  ret i64 %n\n"
      "}\n"
      "define fastcc i64 @work(ptr noundef %this, i64 %n) {\n"
      "  %r = tail call fastcc i64 @survivor(ptr byref(i64) %this, i64 %n)\n"
      "  ret i64 %r\n"
      "}\n"
      "define fastcc i64 @collect(ptr %this, i64 %n, ptr %parent) {\n"
      "  ret i64 %n\n"
      "}\n"
      "define fastcc i64 @caller(ptr %p, i64 %n) {\n"
      "  %r = call fastcc i64 @collect(ptr %p, i64 %n, ptr null)\n"
      "  ret i64 %r\n"
      "}\n"},
    {"root_byval_param",
      "define fastcc i64 @work(ptr noundef byval(i64) %this, i64 %n) {\n"
      "  ret i64 %n\n"
      "}\n"
      "define fastcc i64 @collect(ptr byval(i64) %this, i64 %n, ptr %p) {\n"
      "  ret i64 %n\n"
      "}\n"
      "define fastcc i64 @caller(ptr %p, i64 %n) {\n"
      "  %r = call fastcc i64 @collect(ptr byval(i64) %p, i64 %n, ptr null)\n"
      "  ret i64 %r\n"
      "}\n"},
    {"musttail_forwarded_param",
      "define fastcc i64 @survivor(ptr noundef %this, i64 %n) {\n"
      "  ret i64 %n\n"
      "}\n"
      "define fastcc i64 @work(ptr noundef %this, i64 %n) {\n"
      "  %r = musttail call fastcc i64 @survivor(ptr noundef %this, i64 %n)\n"
      "  ret i64 %r\n"
      "}\n"
      "define fastcc i64 @collect(ptr %this, i64 %n, ptr %parent) {\n"
      "  ret i64 %n\n"
      "}\n"
      "define fastcc i64 @caller(ptr %p, i64 %n) {\n"
      "  %r = call fastcc i64 @collect(ptr %p, i64 %n, ptr null)\n"
      "  ret i64 %r\n"
      "}\n"},
    {"available_externally_survivor",
      "define available_externally fastcc i64 @survivor("
      "ptr dereferenceable(8) %this, i64 %n) {\n"
      "  ret i64 %n\n"
      "}\n"
      "define fastcc i64 @work(ptr noundef %this, i64 %n) {\n"
      "  %r = tail call fastcc i64 @survivor("
      "ptr dereferenceable(8) %this, i64 %n)\n"
      "  ret i64 %r\n"
      "}\n"
      "define fastcc i64 @collect(ptr %this, i64 %n, ptr %parent) {\n"
      "  ret i64 %n\n"
      "}\n"
      "define fastcc i64 @caller(ptr %p, i64 %n) {\n"
      "  %r = call fastcc i64 @collect(ptr %p, i64 %n, ptr null)\n"
      "  ret i64 %r\n"
      "}\n"},
    {"linkonce_odr_survivor",
      "define linkonce_odr fastcc i64 @survivor("
      "ptr dereferenceable(8) %this, i64 %n) {\n"
      "  ret i64 %n\n"
      "}\n"
      "define fastcc i64 @work(ptr noundef %this, i64 %n) {\n"
      "  %r = tail call fastcc i64 @survivor("
      "ptr dereferenceable(8) %this, i64 %n)\n"
      "  ret i64 %r\n"
      "}\n"
      "define fastcc i64 @collect(ptr %this, i64 %n, ptr %parent) {\n"
      "  ret i64 %n\n"
      "}\n"
      "define fastcc i64 @caller(ptr %p, i64 %n) {\n"
      "  %r = call fastcc i64 @collect(ptr %p, i64 %n, ptr null)\n"
      "  ret i64 %r\n"
      "}\n"},
  };
  for(const RejectCase& c : rejects)
  {
    SCOPED_TRACE(c.name);
    ASSERT_NO_FATAL_FAILURE(optimize_module(c.defs, true));
    EXPECT_EQ(module->getFunction("collect"), callee_of_caller());
    EXPECT_TRUE(
      module->getFunction("work")->hasParamAttribute(0,
        llvm::Attribute::NoUndef));
  }
}

TEST_F(GcCalls, CanCollectRedirectsNonCollectingCopiesAndRejectsCollectingPaths)
{
  struct CollectCase
  {
    const char* name;
    const char* defs;
    bool expect_redirect;
  };
  const CollectCase cases[] = {
    {"allocating_copy_with_no_poll_or_collecting_call",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ext_ord(ptr)\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  %r = call ptr @ext_ord(ptr %p)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  %r = call ptr @ext_ord(ptr %p)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", true},
    {"transitive_and_cyclic_non_collecting_copies",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "define ptr @leaf(ptr %ctx, i1 %go) \"" PONY_ATTR_GC_COLLECTING "\" {\n"
      "  br i1 %go, label %rec, label %done\n"
      "rec:\n"
      "  %r = call ptr @helper(ptr %ctx, i1 false)\n"
      "  ret ptr %r\n"
      "done:\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @helper(ptr %ctx, i1 %go) \"" PONY_ATTR_GC_COLLECTING "\" {\n"
      "  %r = call ptr @leaf(ptr %ctx, i1 %go)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %r = call ptr @helper(ptr %ctx, i1 true)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", true},
    {"gc_record_borrow_and_intrinsics_only",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare void @llvm.lifetime.start.p0(ptr)\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %f = alloca ptr\n"
      "  call void @llvm.lifetime.start.p0(ptr %f)\n"
      "  %rec = call ptr asm \"\", \"=r,0\"(ptr %f) \"" PONY_ATTR_GC_RECORD
      "\"\n"
      "  %b = call ptr asm sideeffect \"\", \"=r,0\"(ptr %ctx) \""
      PONY_ATTR_GC_BORROW "\"\n"
      "  %p = call ptr @pony_alloc_small(ptr %b, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", true},
    {"available_externally_non_collecting_helper",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "define available_externally ptr @helper(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", true},
    {"merged_direct_non_collecting_survivor",
      "target datalayout = \"p:64:64\"\n"
      "%tA = type { i64, i64 }\n"
      "%tB = type { i64, i64 }\n"
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "define fastcc %tB @survivor(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  %i = ptrtoint ptr %p to i64\n"
      "  %a = insertvalue %tB poison, i64 %i, 0\n"
      "  %b = insertvalue %tB %a, i64 1, 1\n"
      "  ret %tB %b\n"
      "}\n"
      "define fastcc %tA @work(ptr %ctx) {\n"
      "  %r = tail call fastcc %tA @survivor(ptr %ctx)\n"
      "  ret %tA %r\n"
      "}\n"
      "define fastcc %tA @collect(ptr %ctx, ptr %parent) {\n"
      "  %r = call fastcc %tA @survivor(ptr %ctx)\n"
      "  ret %tA %r\n"
      "}\n"
      "define fastcc %tA @caller(ptr %ctx) {\n"
      "  %r = call fastcc %tA @collect(ptr %ctx, ptr null)\n"
      "  ret %tA %r\n"
      "}\n", true},
    {"direct_poll_stays",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %ctx, ptr %parent, ptr null)\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"inlined_poll_begin_mark_and_finish_stays",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ponyint_gc_begin_mark(ptr, ptr)\n"
      "declare i1 @ponyint_gc_finish(ptr)\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %t = call ptr @ponyint_gc_begin_mark(ptr %ctx, ptr %parent)\n"
      "  %d = call i1 @ponyint_gc_finish(ptr %t)\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"standalone_begin_mark_decl_stays",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ponyint_gc_begin_mark(ptr, ptr)\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %t = call ptr @ponyint_gc_begin_mark(ptr %ctx, ptr %parent)\n"
      "  ret ptr %t\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"thinlto_promoted_begin_mark_decl_stays",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ponyint_gc_begin_mark.llvm.12345(ptr, ptr)\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %t = call ptr @ponyint_gc_begin_mark.llvm.12345(ptr %ctx,"
      " ptr %parent)\n"
      "  ret ptr %t\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"standalone_gc_finish_decl_stays",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare i1 @ponyint_gc_finish(ptr)\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %d = call i1 @ponyint_gc_finish(ptr %ctx)\n"
      "  ret ptr %ctx\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"thinlto_promoted_gc_finish_roots_decl_stays",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare void @gc_finish_roots.llvm.1(ptr, ptr) \""
      PONY_ATTR_GC_FINISH_ROOTS "\"\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  call void @gc_finish_roots.llvm.1(ptr %ctx, ptr %parent)\n"
      "  ret ptr %ctx\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"merged_gc_finish_roots_stays",
      "target datalayout = \"p:64:64\"\n"
      "%tA = type { ptr, i64 }\n"
      "%tB = type { ptr, i64 }\n"
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "define private void @gc_finish_roots(ptr %t, %tB %r) \""
      PONY_ATTR_GC_FINISH_ROOTS "\" { ret void }\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  call void @gc_finish_roots(ptr %ctx, %tA zeroinitializer)\n"
      "  ret ptr %ctx\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"indirect_call_stays",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "define ptr @work(ptr %fp) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %fp, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %fp, ptr %parent) {\n"
      "  %r = call ptr %fp(ptr %parent)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %fp) {\n"
      "  %r = call ptr @collect(ptr %fp, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"unknown_inline_asm_stays",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  call void asm sideeffect \"nop\", \"\"()\n"
      "  ret ptr %ctx\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"cross_pkg_collecting_decl_stays",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @other_gc(ptr, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %r = call ptr @other_gc(ptr %ctx, ptr %parent)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"cross_pkg_needs_poll_call_site_decl_stays",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @other_gc(ptr, ptr)\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %r = call ptr @other_gc(ptr %ctx, ptr %parent) \""
      PONY_ATTR_GC_NEEDS_POLL "\"\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"cross_pkg_gc_frame_md_decl_stays",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @other_gc(ptr, ptr)\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %r = call ptr @other_gc(ptr %ctx, ptr %parent), !" PONY_MD_GC_FRAME
      " !0\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"defined_begin_mark_stays",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "define ptr @ponyint_gc_begin_mark(ptr %ctx, ptr %parent) {\n"
      "  ret ptr %ctx\n"
      "}\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %t = call ptr @ponyint_gc_begin_mark(ptr %ctx, ptr %parent)\n"
      "  ret ptr %t\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"defined_thinlto_begin_mark_stays",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "define ptr @ponyint_gc_begin_mark.llvm.1(ptr %ctx, ptr %parent) {\n"
      "  ret ptr %ctx\n"
      "}\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %t = call ptr @ponyint_gc_begin_mark.llvm.1(ptr %ctx, ptr %parent)\n"
      "  ret ptr %t\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"defined_gc_finish_stays",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "define i1 @ponyint_gc_finish(ptr %ctx) {\n"
      "  ret i1 false\n"
      "}\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %d = call i1 @ponyint_gc_finish(ptr %ctx)\n"
      "  ret ptr %ctx\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"noipa_defined_callee_stays",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "define ptr @helper(ptr %ctx) noipa { ret ptr %ctx }\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"invoke_poll_stays",
      "declare i32 @__gxx_personality_v0(...)\n"
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent)"
      " personality ptr @__gxx_personality_v0 {\n"
      "entry:\n"
      "  %t = invoke ptr @ponyint_gc_poll(ptr %ctx, ptr %parent, ptr null)\n"
      "    to label %ok unwind label %lpad\n"
      "ok:\n"
      "  ret ptr %t\n"
      "lpad:\n"
      "  %lp = landingpad { ptr, i32 } catch ptr null\n"
      "  ret ptr %ctx\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"weak_defined_callee_stays",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "define weak ptr @helper(ptr %ctx) { ret ptr %ctx }\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"transitive_poll_stays",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @helper(ptr %ctx, ptr %parent) {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %ctx, ptr %parent, ptr null)\n"
      "  ret ptr %ctx\n"
      "}\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %r = call ptr @helper(ptr %ctx, ptr %parent)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"poisoned_read_param_guard_preserved",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "define ptr @work(ptr %a) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %a, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %a, ptr %parent) { ret ptr null }\n"
      "define ptr @caller() {\n"
      "  %r = call ptr @collect(ptr poison, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
  };
  // @work allocates in every case, so the late run keeps every call: by then,
  // a copy can have lost its polls (RemoveIdlePolls) and @work can still
  // allocate.
  for(bool early : {false, true})
  {
    for(const CollectCase& c : cases)
    {
      SCOPED_TRACE(c.name);
      SCOPED_TRACE(early ? "early" : "late");
      ASSERT_NO_FATAL_FAILURE(optimize_module(c.defs, early));
      EXPECT_EQ(module->getFunction(
        early && c.expect_redirect ? "work" : "collect"), callee_of_caller());
    }

    SCOPED_TRACE(early ? "early" : "late");
    ASSERT_NO_FATAL_FAILURE(optimize_module(
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null) \"" PONY_ATTR_GC_NEEDS_POLL
      "\"\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @other(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", early));
    EXPECT_EQ(module->getFunction("collect"), callee_of_caller());
    auto* other = llvm::dyn_cast<llvm::CallInst>(
      &module->getFunction("other")->getEntryBlock().front());
    ASSERT_NE(nullptr, other);
    EXPECT_EQ(module->getFunction(early ? "work" : "collect"),
      other->getCalledFunction());

    // (a_ord, a_gc) precedes (b_ord, b_gc) in the pair table: redirecting b_gc
    // inside a_gc leaves a_gc non-collecting, so caller redirects to a_ord
    // early.
    ASSERT_NO_FATAL_FAILURE(optimize_module(
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @a_ord(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  %r = call ptr @b_ord(ptr %p)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @a_gc(ptr %ctx, ptr %parent) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  %r = call ptr @b_gc(ptr %p, ptr %parent)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @b_ord(ptr %p) { ret ptr %p }\n"
      "define ptr @b_gc(ptr %p, ptr %parent) {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @a_gc(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "@entries = constant [4 x ptr] [ptr @a_ord, ptr @a_gc,"
      " ptr @b_ord, ptr @b_gc], !" PONY_MD_GC_PAIRS " !0\n"
      "!0 = !{}\n", early, ""));
    EXPECT_EQ(module->getFunction(early ? "a_ord" : "a_gc"),
      callee_of_caller());

    ASSERT_NO_FATAL_FAILURE(optimize_module(
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @a_ord(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  %r = call ptr @b_ord(ptr %p)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @a_gc(ptr %ctx, ptr %parent) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  %r = call ptr @b_gc(ptr %p, ptr %parent) \"" PONY_ATTR_GC_NEEDS_POLL
      "\"\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @b_ord(ptr %p) { ret ptr %p }\n"
      "define ptr @b_gc(ptr %p, ptr %parent) {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr null, ptr %parent, ptr null)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @a_gc(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "@entries = constant [4 x ptr] [ptr @a_ord, ptr @a_gc,"
      " ptr @b_ord, ptr @b_gc], !" PONY_MD_GC_PAIRS " !0\n"
      "!0 = !{}\n", early, ""));
    EXPECT_EQ(module->getFunction("a_gc"), callee_of_caller());

    // Re-checking after an earlier pair redirects inside helper: (c_ord, c_gc)
    // inspects helper before (a_ord, a_gc) redirects a_gc to allocating a_ord
    // inside helper, so (d_ord, d_gc) must see helper as allocating and keep
    // caller on d_gc. Late, helper keeps its call to a_gc, which doesn't
    // allocate, so caller goes to d_ord.
    ASSERT_NO_FATAL_FAILURE(optimize_module(
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @a_ord(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @a_gc(ptr %ctx, ptr %parent) { ret ptr %ctx }\n"
      "define ptr @helper(ptr %ctx) {\n"
      "  %r = call ptr @a_gc(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @c_ord(ptr %ctx) {\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @c_gc(ptr %ctx, ptr %parent) {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %ctx, ptr %parent, ptr null)\n"
      "  ret ptr %ctx\n"
      "}\n"
      "define ptr @c_caller() {\n"
      "  %r = call ptr @c_gc(ptr poison, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @d_ord(ptr %ctx) {\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @d_gc(ptr %ctx, ptr %parent) {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %ctx, ptr %parent, ptr null)\n"
      "  ret ptr %ctx\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @d_gc(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "@entries = constant [6 x ptr] [ptr @c_ord, ptr @c_gc,"
      " ptr @a_ord, ptr @a_gc, ptr @d_ord, ptr @d_gc], !"
      PONY_MD_GC_PAIRS " !0\n"
      "!0 = !{}\n", early, ""));
    EXPECT_EQ(module->getFunction(early ? "d_gc" : "d_ord"),
      callee_of_caller());

    // Same order sensitivity for collection-free queries: (c_ord, c_gc)
    // inspects helper before (a_ord, a_gc) redirects a_gc to polling a_ord
    // inside helper, so (d_ord, d_gc) must see helper as collecting and keep
    // caller on d_gc. Late, helper keeps its call to a_gc, and caller stays on
    // d_gc because d_ord allocates.
    ASSERT_NO_FATAL_FAILURE(optimize_module(
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @a_ord(ptr %ctx) {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %ctx, ptr null, ptr null)\n"
      "  ret ptr %ctx\n"
      "}\n"
      "define ptr @a_gc(ptr %ctx, ptr %parent) { ret ptr %ctx }\n"
      "define ptr @helper(ptr %ctx) {\n"
      "  %r = call ptr @a_gc(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @c_ord(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @c_gc(ptr %ctx, ptr %parent) {\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @c_caller(ptr %ctx) {\n"
      "  %r = call ptr @c_gc(ptr poison, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @d_ord(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @d_gc(ptr %ctx, ptr %parent) {\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @d_gc(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "@entries = constant [6 x ptr] [ptr @c_ord, ptr @c_gc,"
      " ptr @a_ord, ptr @a_gc, ptr @d_ord, ptr @d_gc], !"
      PONY_MD_GC_PAIRS " !0\n"
      "!0 = !{}\n", early, ""));
    EXPECT_EQ(module->getFunction("d_gc"), callee_of_caller());
  }
}

TEST_F(GcCalls, LowerGcMapsHandlesDeclaredCollectingCopies)
{
  struct DeclCase
  {
    const char* name;
    const char* target;
    bool expect_mapped;
  };
  const DeclCase cases[] = {
    {"declared_collecting_mapped",
      "declare i64 @collect(ptr, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n",
      true},
    {"declared_collecting_align_skipped",
      "declare i64 @collect(ptr, ptr align 8) \"" PONY_ATTR_GC_COLLECTING
      "\"\n", false},
    {"declared_collecting_deref_skipped",
      "declare i64 @collect(ptr, ptr dereferenceable(8)) \""
      PONY_ATTR_GC_COLLECTING "\"\n", false},
    {"declared_collecting_deref_or_null_skipped",
      "declare i64 @collect(ptr, ptr dereferenceable_or_null(8)) \""
      PONY_ATTR_GC_COLLECTING "\"\n", false},
    {"declared_collecting_extern_weak_skipped",
      "declare extern_weak i64 @collect(ptr, ptr) \"" PONY_ATTR_GC_COLLECTING
      "\"\n", false},
    {"declared_collecting_noipa_skipped",
      "declare i64 @collect(ptr, ptr) noipa \"" PONY_ATTR_GC_COLLECTING
      "\"\n", false},
    {"declared_plain_skipped",
      "declare i64 @collect(ptr, ptr)\n", false},
    {"declared_plain_paired_skipped",
      "declare i64 @ord(ptr)\n"
      "declare i64 @collect(ptr, ptr)\n"
      "@pairs = private constant [2 x ptr] [ptr @ord, ptr @collect], !"
        PONY_MD_GC_PAIRS " !0\n!0 = !{}\n", false},
    {"defined_weak_paired_skipped",
      "define i64 @ord(ptr %r) { ret i64 0 }\n"
      "define weak i64 @collect(ptr %r, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" { ret i64 0 }\n"
      "@pairs = private constant [2 x ptr] [ptr @ord, ptr @collect], !"
        PONY_MD_GC_PAIRS " !0\n!0 = !{}\n", false},
    {"defined_noipa_paired_skipped",
      "define i64 @ord(ptr %r) { ret i64 0 }\n"
      "define i64 @collect(ptr %r, ptr %p) noipa \"" PONY_ATTR_GC_COLLECTING
      "\" { ret i64 0 }\n"
      "@pairs = private constant [2 x ptr] [ptr @ord, ptr @collect], !"
        PONY_MD_GC_PAIRS " !0\n!0 = !{}\n", false},
    {"defined_private_unpaired_skipped",
      "define private i64 @collect(ptr %r, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" { ret i64 0 }\n", false},
  };
  for(const DeclCase& c : cases)
  {
    SCOPED_TRACE(c.name);
    // Omit the default PONY_MD_GC_PAIRS table so unpaired cases mirror a
    // ThinLTO caller package that defines no collecting copies of its own.
    ASSERT_NO_FATAL_FAILURE(parse(
      std::string("target triple = \"x86_64-unknown-linux-gnu\"\n"
      "%F = type { ptr, ptr, ptr }\n"
      "!1 = !{ptr @trace, i32 3}\n"
      "declare void @trace(ptr, ptr)\n") + c.target +
      "define void @caller(ptr %parent, ptr %root) {\n"
      "  %frame = alloca %F\n"
      "  %t = getelementptr %F, ptr %frame, i32 0, i32 1\n"
      "  %r = getelementptr %F, ptr %frame, i32 0, i32 2\n"
      "  store ptr %parent, ptr %frame\n"
      "  store ptr @trace, ptr %t\n"
      "  store ptr %root, ptr %r\n"
      "  %id = call ptr asm \"\", \"=r,0\"(ptr %frame) \""
        PONY_ATTR_GC_RECORD "\"\n"
      "  %x = call i64 @collect(ptr %root, ptr %id), !"
        PONY_MD_GC_FRAME " !1\n"
      "  ret void\n"
      "}\n", ""));
    Analyses analyses;
    pony::LowerGcMaps().run(*module, analyses.modules);
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    auto* caller = module->getFunction("caller");
    EXPECT_EQ(c.expect_mapped, caller->hasGC());
    auto* target = module->getFunction("collect");
    llvm::CallInst* call = nullptr;
    for(auto* user : target->users())
      if(auto* inst = llvm::dyn_cast<llvm::CallInst>(user))
        call = inst;
    ASSERT_NE(nullptr, call);
    EXPECT_EQ(c.expect_mapped, call->getOperandBundle("deopt").has_value());
    EXPECT_EQ(c.expect_mapped, call->hasFnAttr("statepoint-id"));
  }

  {
    SCOPED_TRACE("indirect_call_skipped");
    ASSERT_NO_FATAL_FAILURE(parse(
      "target triple = \"x86_64-unknown-linux-gnu\"\n"
      "%F = type { ptr, ptr, ptr }\n"
      "!1 = !{ptr @trace, i32 3}\n"
      "declare void @trace(ptr, ptr)\n"
      "define void @caller(ptr %parent, ptr %root, ptr %fn) {\n"
      "  %frame = alloca %F\n"
      "  %t = getelementptr %F, ptr %frame, i32 0, i32 1\n"
      "  %r = getelementptr %F, ptr %frame, i32 0, i32 2\n"
      "  store ptr %parent, ptr %frame\n"
      "  store ptr @trace, ptr %t\n"
      "  store ptr %root, ptr %r\n"
      "  %id = call ptr asm \"\", \"=r,0\"(ptr %frame) \""
        PONY_ATTR_GC_RECORD "\"\n"
      "  %x = call i64 %fn(ptr %root, ptr %id), !" PONY_MD_GC_FRAME " !1\n"
      "  ret void\n"
      "}\n", ""));
    Analyses analyses;
    pony::LowerGcMaps().run(*module, analyses.modules);
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_FALSE(module->getFunction("caller")->hasGC());
  }
}

TEST_F(GcCalls, OptimizeGcCallsRespectsCrossModuleFreeAttributes)
{
  struct AttrCase
  {
    const char* name;
    const char* defs;
    bool expect_redirect;
    // The ordinary method allocates, so the late run keeps the call.
    bool only_early = false;
  };
  const AttrCase cases[] = {
    {"alloc_free_decl_redirects",
      "declare ptr @helper(ptr) \"" PONY_ATTR_GC_ALLOC_FREE "\"\n"
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %ctx, ptr %parent, ptr null)\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", true},
    {"plain_decl_stays",
      "declare ptr @helper(ptr)\n"
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %ctx, ptr %parent, ptr null)\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"alloc_free_noipa_decl_stays",
      "declare ptr @helper(ptr) noipa \"" PONY_ATTR_GC_ALLOC_FREE "\"\n"
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %ctx, ptr %parent, ptr null)\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"alloc_free_extern_weak_decl_stays",
      "declare extern_weak ptr @helper(ptr) \"" PONY_ATTR_GC_ALLOC_FREE "\"\n"
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %ctx, ptr %parent, ptr null)\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"alloc_free_ignored_on_allocating_def",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @helper(ptr %ctx) \"" PONY_ATTR_GC_ALLOC_FREE "\" {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %ctx, ptr %parent, ptr null)\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"collect_free_decl_redirects",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ext_gc(ptr, ptr) \"" PONY_ATTR_GC_COLLECTING "\" \""
        PONY_ATTR_GC_COLLECT_FREE "\"\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %r = call ptr @ext_gc(ptr %ctx, ptr %parent), !"
        PONY_MD_GC_FRAME " !0\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", true, true},
    {"collect_free_needs_poll_call_site_stays",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ext_gc(ptr, ptr) \"" PONY_ATTR_GC_COLLECTING "\" \""
        PONY_ATTR_GC_COLLECT_FREE "\"\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %r = call ptr @ext_gc(ptr %ctx, ptr %parent) \""
        PONY_ATTR_GC_NEEDS_POLL "\"\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"collect_free_overrides_fn_level_needs_poll",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ext_gc(ptr, ptr) \"" PONY_ATTR_GC_COLLECTING "\" \""
        PONY_ATTR_GC_NEEDS_POLL "\" \"" PONY_ATTR_GC_COLLECT_FREE "\"\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %r = call ptr @ext_gc(ptr %ctx, ptr %parent), !"
        PONY_MD_GC_FRAME " !0\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", true, true},
    {"collect_free_extern_weak_decl_stays",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare extern_weak ptr @ext_gc(ptr, ptr) \"" PONY_ATTR_GC_COLLECTING
      "\" \"" PONY_ATTR_GC_COLLECT_FREE "\"\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %r = call ptr @ext_gc(ptr %ctx, ptr %parent)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"collect_free_noipa_decl_stays",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ext_gc(ptr, ptr) noipa \"" PONY_ATTR_GC_COLLECTING "\" \""
        PONY_ATTR_GC_COLLECT_FREE "\"\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %r = call ptr @ext_gc(ptr %ctx, ptr %parent)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    {"collect_free_ignored_on_polling_def",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @ext_gc(ptr %ctx, ptr %parent) \""
        PONY_ATTR_GC_COLLECTING "\" \"" PONY_ATTR_GC_COLLECT_FREE "\" {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %ctx, ptr %parent, ptr null)\n"
      "  ret ptr %ctx\n"
      "}\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %r = call ptr @ext_gc(ptr %ctx, ptr %parent)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    // can_allocate counts the store, because it could be the runtime's. So the
    // late run redirects the call only because @work has the mark.
    {"never_due_copy_of_never_due_def_redirects",
      "define ptr @work(ptr %ctx) \"" PONY_ATTR_GC_NEVER_DUE "\" {\n"
      "  store i64 1, ptr %ctx\n"
      "  ret ptr %ctx\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) \""
        PONY_ATTR_GC_NEVER_DUE "\" {\n"
      "  store i64 1, ptr %ctx\n"
      "  ret ptr %ctx\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", true},
    // can_allocate counts the store in @helper, so only the mark lets the late
    // run redirect the call.
    {"never_due_helper_redirects",
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @helper(ptr %ctx) \"" PONY_ATTR_GC_NEVER_DUE "\" {\n"
      "  store i64 1, ptr %ctx\n"
      "  ret ptr %ctx\n"
      "}\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %ctx, ptr %parent, ptr null)\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", true},
    {"alloc_free_imported_helper_redirects",
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define available_externally ptr @helper(ptr %ctx) \""
        PONY_ATTR_GC_ALLOC_FREE "\" {\n"
      "  store i64 1, ptr %ctx\n"
      "  ret ptr %ctx\n"
      "}\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %ctx, ptr %parent, ptr null)\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", true},
    {"unmarked_helper_that_stores_stays",
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @helper(ptr %ctx) {\n"
      "  store i64 1, ptr %ctx\n"
      "  ret ptr %ctx\n"
      "}\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %ctx, ptr %parent, ptr null)\n"
      "  %r = call ptr @helper(ptr %ctx)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", false},
    // HeapToStack can remove the allocations of the copy and leave those of the
    // ordinary method.
    {"never_due_copy_of_allocating_def_redirects_only_early",
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "define ptr @work(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @collect(ptr %ctx, ptr %parent) \""
        PONY_ATTR_GC_NEVER_DUE "\" {\n"
      "  ret ptr %ctx\n"
      "}\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @collect(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n", true, true},
  };
  for(bool early : {false, true})
  {
    for(const AttrCase& c : cases)
    {
      SCOPED_TRACE(c.name);
      SCOPED_TRACE(early ? "early" : "late");
      ASSERT_NO_FATAL_FAILURE(optimize_module(c.defs, early));
      bool redirects = c.expect_redirect && (early || !c.only_early);
      EXPECT_EQ(module->getFunction(redirects ? "work" : "collect"),
        callee_of_caller());
    }
  }
}

TEST_F(GcCalls, GenSplitPrepareRedirectsCrossPackageAndStampsAttributes)
{
  auto parse_mod = [&](const std::string& ir) -> std::unique_ptr<llvm::Module>
  {
    llvm::SMDiagnostic diag;
    auto m = llvm::parseAssemblyString(ir, diag, ctx);
    EXPECT_NE(nullptr, m) << diag.getMessage().str();
    return m;
  };
  auto run_prepare = [&](std::vector<llvm::Module*> mods)
  {
    std::vector<LLVMModuleRef> raw;
    for(llvm::Module* m : mods)
    {
      ASSERT_NE(nullptr, m);
      raw.push_back(llvm::wrap(m));
    }
    gensplit_prepare_gc_modules(raw.data(), raw.size());
    for(llvm::Module* m : mods)
      ASSERT_FALSE(llvm::verifyModule(*m, &llvm::errs()));
  };
  auto call_in = [](llvm::Module& m, const char* fn_name) -> llvm::CallInst*
  {
    auto* f = m.getFunction(fn_name);
    if(f == nullptr)
      return nullptr;
    for(auto& bb : *f)
      for(auto& inst : bb)
        if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
          if(!call->isInlineAsm())
            return call;
    return nullptr;
  };

  // Cross-module decls use CallingConv::C (codegen_resolve_function) while
  // calls and definitions use fastcc.
  {
    SCOPED_TRACE("cross_pkg_alloc_free_and_dead_frame");
    auto caller_mod = parse_mod(
      "%F = type { ptr, ptr, ptr }\n"
      "declare hidden i1 @fib_gc(ptr, i64, ptr) \"" PONY_ATTR_GC_COLLECTING
      "\"\n"
      "define private void @trace(ptr %ctx, ptr %f) { ret void }\n"
      "define fastcc i1 @caller(ptr %this, i64 %n, ptr %root) {\n"
      "  %frame = alloca %F, align 8\n"
      "  %t = getelementptr %F, ptr %frame, i32 0, i32 1\n"
      "  %r = getelementptr %F, ptr %frame, i32 0, i32 2\n"
      "  store ptr null, ptr %frame\n"
      "  store ptr @trace, ptr %t\n"
      "  store ptr %root, ptr %r\n"
      "  %rec = call ptr asm \"\", \"=r,0\"(ptr %frame) \""
        PONY_ATTR_GC_RECORD "\"\n"
      "  %res = call fastcc i1 @fib_gc(ptr %this, i64 %n, ptr %rec), !"
        PONY_MD_GC_FRAME " !1\n"
      "  ret i1 %res\n"
      "}\n"
      "!1 = !{ptr @trace, i32 3}\n");
    auto callee_mod = parse_mod(
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define hidden fastcc zeroext i1 @fib(ptr %this, i64 %n) \""
        PONY_ATTR_GENERATED "\" {\n"
      "  %z = icmp eq i64 %n, 0\n"
      "  ret i1 %z\n"
      "}\n"
      "define hidden fastcc i1 @fib_gc(ptr %this, i64 %n, ptr %p) \""
        PONY_ATTR_GC_COLLECTING "\" \"" PONY_ATTR_GENERATED "\" {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr null, ptr %p, ptr null)\n"
      "  %z = icmp eq i64 %n, 0\n"
      "  ret i1 %z\n"
      "}\n"
      "@pairs = private constant [2 x ptr] [ptr @fib, ptr @fib_gc], !"
        PONY_MD_GC_PAIRS " !0\n"
      "!0 = !{}\n");
    ASSERT_NO_FATAL_FAILURE(run_prepare({caller_mod.get(), callee_mod.get()}));
    auto* call = call_in(*caller_mod, "caller");
    ASSERT_NE(nullptr, call);
    auto* fib_decl = caller_mod->getFunction("fib");
    ASSERT_NE(nullptr, fib_decl);
    EXPECT_EQ(fib_decl, call->getCalledFunction());
    EXPECT_EQ(llvm::CallingConv::Fast, call->getCallingConv());
    EXPECT_TRUE(fib_decl->hasRetAttribute(llvm::Attribute::ZExt));
    EXPECT_FALSE(fib_decl->hasFnAttribute(PONY_ATTR_GENERATED));
    EXPECT_TRUE(fib_decl->hasFnAttribute(PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_TRUE(caller_mod->getFunction("caller")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_FALSE(fib_decl->hasFnAttribute(PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_FALSE(callee_mod->getFunction("fib")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_FALSE(callee_mod->getFunction("fib_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_FALSE(caller_mod->getFunction("fib_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_EQ(nullptr, caller_mod->getFunction("trace"));
    for(auto& inst : caller_mod->getFunction("caller")->getEntryBlock())
      EXPECT_FALSE(llvm::isa<llvm::AllocaInst>(&inst));
  }

  {
    SCOPED_TRACE("preexisting_ordinary_decl_ccc");
    auto caller_mod = parse_mod(
      "declare hidden i64 @work(i64)\n"
      "declare hidden i64 @work_gc(i64, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "define fastcc i64 @caller(i64 %n) {\n"
      "  %r = call fastcc i64 @work_gc(i64 %n, ptr null)\n"
      "  ret i64 %r\n"
      "}\n");
    auto callee_mod = parse_mod(
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define hidden fastcc i64 @work(i64 %n) { ret i64 %n }\n"
      "define hidden fastcc i64 @work_gc(i64 %n, ptr %p) \""
        PONY_ATTR_GC_COLLECTING "\" {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr null, ptr %p, ptr null)\n"
      "  ret i64 %n\n"
      "}\n"
      "@pairs = private constant [2 x ptr] [ptr @work, ptr @work_gc], !"
        PONY_MD_GC_PAIRS " !0\n"
      "!0 = !{}\n");
    ASSERT_NO_FATAL_FAILURE(run_prepare({caller_mod.get(), callee_mod.get()}));
    auto* call = call_in(*caller_mod, "caller");
    ASSERT_NE(nullptr, call);
    EXPECT_EQ(caller_mod->getFunction("work"), call->getCalledFunction());
    EXPECT_EQ(llvm::CallingConv::Fast, call->getCallingConv());
  }

  {
    SCOPED_TRACE("cross_pkg_collect_free_and_3mod_fixpoint");
    auto mod_c = parse_mod(
      "declare ptr @b_gc(ptr, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "define ptr @caller(ptr %ctx) {\n"
      "  %r = call ptr @b_gc(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n");
    auto mod_b = parse_mod(
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @a_gc(ptr, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "define ptr @b_ord(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @b_gc(ptr %ctx, ptr %p) \"" PONY_ATTR_GC_COLLECTING "\" {\n"
      "  %r = call ptr @a_gc(ptr %ctx, ptr %p)\n"
      "  %q = call ptr @pony_alloc_small(ptr %r, i32 0)\n"
      "  ret ptr %q\n"
      "}\n"
      "@pairs = private constant [2 x ptr] [ptr @b_ord, ptr @b_gc], !"
        PONY_MD_GC_PAIRS " !0\n"
      "!0 = !{}\n");
    auto mod_a = parse_mod(
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @a_ord(ptr %ctx) { ret ptr %ctx }\n"
      "define ptr @a_gc(ptr %ctx, ptr %p) \"" PONY_ATTR_GC_COLLECTING "\" {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %ctx, ptr %p, ptr null)\n"
      "  ret ptr %ctx\n"
      "}\n"
      "@pairs = private constant [2 x ptr] [ptr @a_ord, ptr @a_gc], !"
        PONY_MD_GC_PAIRS " !0\n"
      "!0 = !{}\n");
    ASSERT_NO_FATAL_FAILURE(run_prepare(
      {mod_c.get(), mod_b.get(), mod_a.get()}));
    auto* call_c = call_in(*mod_c, "caller");
    ASSERT_NE(nullptr, call_c);
    EXPECT_EQ(mod_c->getFunction("b_ord"), call_c->getCalledFunction());
    EXPECT_TRUE(mod_b->getFunction("b_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_TRUE(mod_c->getFunction("b_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_FALSE(mod_a->getFunction("a_ord")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_FALSE(mod_a->getFunction("a_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_FALSE(mod_b->getFunction("a_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
  }

  {
    SCOPED_TRACE("cross_module_definitions_traversal");
    auto mod_a = parse_mod(
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "declare ptr @ext_pure(ptr)\n"
      "declare ptr @ext_alloc(ptr)\n"
      "declare ptr @ext_unred_gc(ptr, ptr)\n"
      "declare ptr @ext_weak(ptr)\n"
      "declare ptr @ext_nonpoll_gc(ptr, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "declare ptr @ext_polls_plain(ptr)\n"
      "declare i32 @ext_pure_badtype(ptr)\n"
      "declare i32 @ext_nonpoll_badtype(ptr)\n"
      "define ptr @ord_pure(ptr %x) {\n"
      "  %r = call ptr @ext_pure(ptr %x)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @gc_pure(ptr %x, ptr %p) \"" PONY_ATTR_GC_COLLECTING "\" {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %x, ptr %p, ptr null)\n"
      "  %r = call ptr @ext_pure(ptr %x)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @ord_alloc(ptr %x) {\n"
      "  %r = call ptr @ext_alloc(ptr %x)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @gc_alloc(ptr %x, ptr %p) \"" PONY_ATTR_GC_COLLECTING "\" {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %x, ptr %p, ptr null)\n"
      "  %r = call ptr @ext_alloc(ptr %x)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @ord_unred(ptr %x) {\n"
      "  %r = call ptr @ext_unred_gc(ptr poison, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @ord_weak(ptr %x) {\n"
      "  %r = call ptr @ext_weak(ptr %x)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @gc_weak(ptr %x, ptr %p) \"" PONY_ATTR_GC_COLLECTING "\" {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %x, ptr %p, ptr null)\n"
      "  %r = call ptr @ext_weak(ptr %x)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @c_ord_nonpoll(ptr %x) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %x, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @c_gc_nonpoll(ptr %x, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" {\n"
      "  %r = call ptr @ext_nonpoll_gc(ptr %x, ptr %p)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @c_ord_polls(ptr %x) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %x, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @c_gc_polls(ptr %x, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" {\n"
      "  %r = call ptr @ext_polls_plain(ptr %x)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @c_ord_weak(ptr %x) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %x, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @c_gc_weak(ptr %x, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" {\n"
      "  %r = call ptr @ext_weak(ptr %x)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @call_pure(ptr %x) {\n"
      "  %r = call ptr @gc_pure(ptr %x, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @call_alloc(ptr %x) {\n"
      "  %r = call ptr @gc_alloc(ptr %x, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @call_weak(ptr %x) {\n"
      "  %r = call ptr @gc_weak(ptr %x, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @call_c_nonpoll(ptr %x) {\n"
      "  %r = call ptr @c_gc_nonpoll(ptr %x, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @call_c_polls(ptr %x) {\n"
      "  %r = call ptr @c_gc_polls(ptr %x, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @call_c_weak(ptr %x) {\n"
      "  %r = call ptr @c_gc_weak(ptr %x, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "define i32 @ord_badtype(ptr %x) {\n"
      "  %r = call i32 @ext_pure_badtype(ptr %x)\n"
      "  ret i32 %r\n"
      "}\n"
      "define i32 @gc_badtype(ptr %x, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %x, ptr %p, ptr null)\n"
      "  %r = call i32 @ext_pure_badtype(ptr %x)\n"
      "  ret i32 %r\n"
      "}\n"
      "define i32 @call_badtype(ptr %x) {\n"
      "  %r = call i32 @gc_badtype(ptr %x, ptr null)\n"
      "  ret i32 %r\n"
      "}\n"
      "define ptr @c_ord_badtype(ptr %x) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %x, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @c_gc_badtype(ptr %x, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" {\n"
      "  %r = call i32 @ext_nonpoll_badtype(ptr %x)\n"
      "  ret ptr %x\n"
      "}\n"
      "define ptr @call_c_badtype(ptr %x) {\n"
      "  %r = call ptr @c_gc_badtype(ptr %x, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "@pairs = private constant [16 x ptr] ["
      " ptr @ord_pure, ptr @gc_pure,"
      " ptr @ord_alloc, ptr @gc_alloc,"
      " ptr @ord_weak, ptr @gc_weak,"
      " ptr @c_ord_nonpoll, ptr @c_gc_nonpoll,"
      " ptr @c_ord_polls, ptr @c_gc_polls,"
      " ptr @c_ord_weak, ptr @c_gc_weak,"
      " ptr @ord_badtype, ptr @gc_badtype,"
      " ptr @c_ord_badtype, ptr @c_gc_badtype], !" PONY_MD_GC_PAIRS " !0\n"
      "!0 = !{}\n");
    auto mod_b = parse_mod(
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @ext_pure(ptr %x) { ret ptr %x }\n"
      "define ptr @ext_pure_badtype(ptr %x) { ret ptr %x }\n"
      "define ptr @ext_nonpoll_badtype(ptr %x) { ret ptr %x }\n"
      "define ptr @ext_alloc(ptr %x) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %x, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @ext_unred_ord(ptr %x) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %x, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @ext_unred_gc(ptr %x, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" { ret ptr null }\n"
      "define weak ptr @ext_weak(ptr %x) { ret ptr %x }\n"
      "define ptr @ext_nonpoll_gc(ptr %x, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" {\n"
      "  %q = call ptr @pony_alloc_small(ptr %x, i32 0)\n"
      "  ret ptr %q\n"
      "}\n"
      "define ptr @ext_polls_plain(ptr %x) {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %x, ptr null, ptr null)\n"
      "  ret ptr %x\n"
      "}\n"
      "@pairs = private constant [2 x ptr] ["
      " ptr @ext_unred_ord, ptr @ext_unred_gc], !" PONY_MD_GC_PAIRS " !0\n"
      "!0 = !{}\n");
    ASSERT_NO_FATAL_FAILURE(run_prepare({mod_a.get(), mod_b.get()}));
    EXPECT_EQ(mod_a->getFunction("ord_pure"),
      call_in(*mod_a, "call_pure")->getCalledFunction());
    EXPECT_TRUE(mod_a->getFunction("ord_pure")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_EQ(mod_a->getFunction("gc_alloc"),
      call_in(*mod_a, "call_alloc")->getCalledFunction());
    EXPECT_FALSE(mod_a->getFunction("ord_alloc")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_EQ(mod_a->getFunction("ext_unred_gc"),
      call_in(*mod_a, "ord_unred")->getCalledFunction());
    EXPECT_FALSE(mod_a->getFunction("ord_unred")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_EQ(mod_a->getFunction("gc_weak"),
      call_in(*mod_a, "call_weak")->getCalledFunction());
    EXPECT_FALSE(mod_a->getFunction("ord_weak")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_EQ(mod_a->getFunction("c_ord_nonpoll"),
      call_in(*mod_a, "call_c_nonpoll")->getCalledFunction());
    EXPECT_TRUE(mod_a->getFunction("c_gc_nonpoll")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_EQ(mod_a->getFunction("c_gc_polls"),
      call_in(*mod_a, "call_c_polls")->getCalledFunction());
    EXPECT_FALSE(mod_a->getFunction("c_gc_polls")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_EQ(mod_a->getFunction("c_gc_weak"),
      call_in(*mod_a, "call_c_weak")->getCalledFunction());
    EXPECT_FALSE(mod_a->getFunction("c_gc_weak")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_EQ(mod_a->getFunction("gc_badtype"),
      call_in(*mod_a, "call_badtype")->getCalledFunction());
    EXPECT_FALSE(mod_a->getFunction("ord_badtype")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_EQ(mod_a->getFunction("c_gc_badtype"),
      call_in(*mod_a, "call_c_badtype")->getCalledFunction());
    EXPECT_FALSE(mod_a->getFunction("c_gc_badtype")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
  }

  {
    SCOPED_TRACE("cross_pkg_ub_attr_stripping_and_read_param_guard");
    // fwd precedes unused_ord in @pairs so mod_a's new fwd decl exists before
    // unused_ord strips noundef.
    auto mod_a = parse_mod(
      "declare ptr @fwd_gc(ptr, ptr, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "declare ptr @unused_gc(ptr, ptr, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "declare ptr @used_gc(ptr, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "define ptr @caller_fwd(ptr %a, ptr %b) {\n"
      "  %r = call ptr @fwd_gc(ptr %a, ptr %b, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller_unused(ptr %x) {\n"
      "  %r = call ptr @unused_gc(ptr poison, ptr %x, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @caller_used() {\n"
      "  %r = call ptr @used_gc(ptr poison, ptr null)\n"
      "  ret ptr %r\n"
      "}\n");
    auto mod_b = parse_mod(
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @fwd(ptr noundef %a, ptr %b) { ret ptr %b }\n"
      "define ptr @fwd_gc(ptr %a, ptr %b, ptr %p) \""
        PONY_ATTR_GC_COLLECTING "\" {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %a, ptr %p, ptr null)\n"
      "  ret ptr %b\n"
      "}\n"
      "define ptr @unused_ord(ptr dereferenceable(8) noundef %a, ptr %b) {\n"
      "  %r = call ptr @fwd(ptr noundef %a, ptr %b)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @unused_gc(ptr %a, ptr %b, ptr %p) \""
        PONY_ATTR_GC_COLLECTING "\" {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr null, ptr %p, ptr null)\n"
      "  ret ptr %b\n"
      "}\n"
      "define ptr @used_ord(ptr %a) { ret ptr %a }\n"
      "define ptr @used_gc(ptr %a, ptr %p) \"" PONY_ATTR_GC_COLLECTING "\" {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr null, ptr %p, ptr null)\n"
      "  ret ptr null\n"
      "}\n"
      "@pairs = private constant [6 x ptr] [ptr @fwd, ptr @fwd_gc,"
      " ptr @unused_ord, ptr @unused_gc,"
      " ptr @used_ord, ptr @used_gc], !" PONY_MD_GC_PAIRS " !0\n"
      "!0 = !{}\n");
    auto mod_c = parse_mod(
      "declare ptr @unused_ord(ptr dereferenceable(8) noundef, ptr)\n"
      "declare ptr @fwd(ptr noundef, ptr)\n");
    ASSERT_NO_FATAL_FAILURE(run_prepare(
      {mod_a.get(), mod_b.get(), mod_c.get()}));
    auto* call_u = call_in(*mod_a, "caller_unused");
    ASSERT_NE(nullptr, call_u);
    auto* ord_a = mod_a->getFunction("unused_ord");
    ASSERT_NE(nullptr, ord_a);
    EXPECT_EQ(ord_a, call_u->getCalledFunction());
    EXPECT_FALSE(ord_a->hasParamAttribute(0, llvm::Attribute::NoUndef));
    EXPECT_FALSE(ord_a->hasParamAttribute(0, llvm::Attribute::Dereferenceable));
    auto* fwd_a = mod_a->getFunction("fwd");
    ASSERT_NE(nullptr, fwd_a);
    EXPECT_FALSE(fwd_a->hasParamAttribute(0, llvm::Attribute::NoUndef));
    EXPECT_FALSE(mod_b->getFunction("unused_ord")->hasParamAttribute(
      0, llvm::Attribute::NoUndef));
    EXPECT_FALSE(mod_b->getFunction("fwd")->hasParamAttribute(
      0, llvm::Attribute::NoUndef));
    EXPECT_FALSE(mod_c->getFunction("unused_ord")->hasParamAttribute(
      0, llvm::Attribute::NoUndef));
    EXPECT_FALSE(mod_c->getFunction("unused_ord")->hasParamAttribute(
      0, llvm::Attribute::Dereferenceable));
    EXPECT_FALSE(mod_c->getFunction("fwd")->hasParamAttribute(
      0, llvm::Attribute::NoUndef));
    auto* call_used = call_in(*mod_a, "caller_used");
    ASSERT_NE(nullptr, call_used);
    EXPECT_EQ(mod_a->getFunction("used_gc"), call_used->getCalledFunction());
  }

  {
    SCOPED_TRACE("local_linkage_and_decl_guards");
    auto mod_a = parse_mod(
      "@ord_gv = global i64 0\n"
      "define internal i64 @ord_local(i64 %n) { ret i64 %n }\n"
      "declare i64 @loc_ord(i64)\n"
      "declare i64 @loc_ord_gc(i64, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "declare i64 @priv_gc(i64, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "declare i64 @ord_local_gc(i64, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "declare i64 @ord_gv_gc(i64, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "declare extern_weak i64 @ew_gc(i64, ptr) \"" PONY_ATTR_GC_COLLECTING
      "\"\n"
      "declare i64 @noipa_gc(i64, ptr) noipa \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "declare i32 @badtype_gc(i64, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "declare i64 @badcc_gc(i64, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "declare extern_weak i64 @ew_ord(i64)\n"
      "declare i64 @ew_ord_gc(i64, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "declare i32 @badtype_ord(i64)\n"
      "declare i64 @badtype_ord_gc(i64, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "define i64 @c1(i64 %n) {\n"
      "  %r = call i64 @loc_ord_gc(i64 %n, ptr null)\n"
      "  ret i64 %r\n"
      "}\n"
      "define i64 @c2(i64 %n) {\n"
      "  %r = call i64 @priv_gc(i64 %n, ptr null)\n"
      "  ret i64 %r\n"
      "}\n"
      "define i64 @c3(i64 %n) {\n"
      "  %r = call i64 @ord_local_gc(i64 %n, ptr null)\n"
      "  ret i64 %r\n"
      "}\n"
      "define i64 @c4(i64 %n) {\n"
      "  %r = call i64 @ord_gv_gc(i64 %n, ptr null)\n"
      "  ret i64 %r\n"
      "}\n"
      "define i64 @c5(i64 %n) {\n"
      "  %r = call i64 @ew_gc(i64 %n, ptr null)\n"
      "  ret i64 %r\n"
      "}\n"
      "define i64 @c6(i64 %n) {\n"
      "  %r = call i64 @noipa_gc(i64 %n, ptr null)\n"
      "  ret i64 %r\n"
      "}\n"
      "define i32 @c7(i64 %n) {\n"
      "  %r = call i32 @badtype_gc(i64 %n, ptr null)\n"
      "  ret i32 %r\n"
      "}\n"
      "define i64 @c8(i64 %n) {\n"
      "  %r = call i64 @badcc_gc(i64 %n, ptr null)\n"
      "  ret i64 %r\n"
      "}\n"
      "define i64 @c9(i64 %n) {\n"
      "  %r = call i64 @ew_ord_gc(i64 %n, ptr null)\n"
      "  ret i64 %r\n"
      "}\n"
      "define i64 @c10(i64 %n) {\n"
      "  %r = call i64 @badtype_ord_gc(i64 %n, ptr null)\n"
      "  ret i64 %r\n"
      "}\n");
    auto mod_b = parse_mod(
      "define internal i64 @loc_ord(i64 %n) { ret i64 %n }\n"
      "define i64 @loc_ord_gc(i64 %n, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" { ret i64 %n }\n"
      "define i64 @priv_ord(i64 %n) { ret i64 %n }\n"
      "define private i64 @priv_gc(i64 %n, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" { ret i64 %n }\n"
      "define i64 @ord_local(i64 %n) { ret i64 %n }\n"
      "define i64 @ord_local_gc(i64 %n, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" { ret i64 %n }\n"
      "define i64 @ord_gv(i64 %n) { ret i64 %n }\n"
      "define i64 @ord_gv_gc(i64 %n, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" { ret i64 %n }\n"
      "define i64 @ew_ord_ok(i64 %n) { ret i64 %n }\n"
      "define i64 @ew_gc(i64 %n, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" { ret i64 %n }\n"
      "define i64 @noipa_ord_ok(i64 %n) { ret i64 %n }\n"
      "define i64 @noipa_gc(i64 %n, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" { ret i64 %n }\n"
      "define i64 @badtype_ord_ok(i64 %n) { ret i64 %n }\n"
      "define i64 @badtype_gc(i64 %n, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" { ret i64 %n }\n"
      "define fastcc i64 @badcc_ord(i64 %n) { ret i64 %n }\n"
      "define fastcc i64 @badcc_gc(i64 %n, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" { ret i64 %n }\n"
      "define i64 @ew_ord(i64 %n) { ret i64 %n }\n"
      "define i64 @ew_ord_gc(i64 %n, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" { ret i64 %n }\n"
      "define i64 @badtype_ord(i64 %n) { ret i64 %n }\n"
      "define i64 @badtype_ord_gc(i64 %n, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" { ret i64 %n }\n"
      "@pairs = private constant [20 x ptr] ["
      " ptr @loc_ord, ptr @loc_ord_gc,"
      " ptr @priv_ord, ptr @priv_gc,"
      " ptr @ord_local, ptr @ord_local_gc,"
      " ptr @ord_gv, ptr @ord_gv_gc,"
      " ptr @ew_ord_ok, ptr @ew_gc,"
      " ptr @noipa_ord_ok, ptr @noipa_gc,"
      " ptr @badtype_ord_ok, ptr @badtype_gc,"
      " ptr @badcc_ord, ptr @badcc_gc,"
      " ptr @ew_ord, ptr @ew_ord_gc,"
      " ptr @badtype_ord, ptr @badtype_ord_gc], !" PONY_MD_GC_PAIRS " !0\n"
      "!0 = !{}\n");
    ASSERT_NO_FATAL_FAILURE(run_prepare({mod_a.get(), mod_b.get()}));
    EXPECT_EQ(mod_a->getFunction("loc_ord_gc"),
      call_in(*mod_a, "c1")->getCalledFunction());
    EXPECT_EQ(mod_a->getFunction("priv_gc"),
      call_in(*mod_a, "c2")->getCalledFunction());
    EXPECT_EQ(mod_a->getFunction("ord_local_gc"),
      call_in(*mod_a, "c3")->getCalledFunction());
    EXPECT_EQ(mod_a->getFunction("ord_gv_gc"),
      call_in(*mod_a, "c4")->getCalledFunction());
    EXPECT_EQ(nullptr, mod_a->getFunction("ord_gv.1"));
    EXPECT_EQ(mod_a->getFunction("ew_gc"),
      call_in(*mod_a, "c5")->getCalledFunction());
    EXPECT_EQ(mod_a->getFunction("noipa_gc"),
      call_in(*mod_a, "c6")->getCalledFunction());
    EXPECT_EQ(mod_a->getFunction("badtype_gc"),
      call_in(*mod_a, "c7")->getCalledFunction());
    EXPECT_EQ(mod_a->getFunction("badcc_gc"),
      call_in(*mod_a, "c8")->getCalledFunction());
    EXPECT_EQ(mod_a->getFunction("ew_ord_gc"),
      call_in(*mod_a, "c9")->getCalledFunction());
    EXPECT_EQ(mod_a->getFunction("badtype_ord_gc"),
      call_in(*mod_a, "c10")->getCalledFunction());
    EXPECT_TRUE(mod_b->getFunction("loc_ord")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_FALSE(mod_a->getFunction("loc_ord")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_TRUE(mod_b->getFunction("priv_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_FALSE(mod_a->getFunction("priv_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
  }

  {
    SCOPED_TRACE("stamping_exclusions");
    // Pure dup_fn and dup_gc appear in mod_a first so failing to mark
    // duplicate definitions ambiguous would stamp mod_a's definitions and
    // mod_c's declarations. reaches_unredirected is in @pairs with a caller so
    // redirection analysis runs on it without stamping PONY_ATTR_GC_ALLOC_FREE.
    auto mod_a = parse_mod(
      "declare ptr @weak_fn(ptr)\n"
      "declare ptr @avail_fn(ptr)\n"
      "declare ptr @noipa_def(ptr)\n"
      "declare ptr @odr_fn(ptr)\n"
      "declare ptr @weak_gc(ptr, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "declare ptr @avail_gc(ptr, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "declare ptr @noipa_def_gc(ptr, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "declare ptr @odr_gc(ptr, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "declare extern_weak ptr @valid_pure(ptr)\n"
      "declare ptr @valid_pure_noipa(ptr) noipa\n"
      "declare i32 @valid_pure_badtype(ptr)\n"
      "declare extern_weak ptr @valid_nonpoll_gc(ptr, ptr) \""
        PONY_ATTR_GC_COLLECTING "\"\n"
      "declare ptr @valid_nonpoll_noipa_gc(ptr, ptr) noipa \""
        PONY_ATTR_GC_COLLECTING "\"\n"
      "declare i32 @valid_nonpoll_badtype_gc(ptr, ptr) \""
        PONY_ATTR_GC_COLLECTING "\"\n"
      "define ptr @dup_fn(ptr %ctx) { ret ptr %ctx }\n"
      "define ptr @dup_gc(ptr %ctx, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" { ret ptr %ctx }\n");
    auto mod_b = parse_mod(
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define weak ptr @weak_fn(ptr %ctx) { ret ptr %ctx }\n"
      "define available_externally ptr @avail_fn(ptr %ctx) { ret ptr %ctx }\n"
      "define ptr @noipa_def(ptr %ctx) noipa { ret ptr %ctx }\n"
      "define linkonce_odr ptr @odr_fn(ptr %ctx) { ret ptr %ctx }\n"
      "define weak ptr @weak_gc(ptr %ctx, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" { ret ptr %ctx }\n"
      "define available_externally ptr @avail_gc(ptr %ctx, ptr %p) \""
        PONY_ATTR_GC_COLLECTING "\" { ret ptr %ctx }\n"
      "define ptr @noipa_def_gc(ptr %ctx, ptr %p) noipa \""
        PONY_ATTR_GC_COLLECTING "\" { ret ptr %ctx }\n"
      "define linkonce_odr ptr @odr_gc(ptr %ctx, ptr %p) \""
        PONY_ATTR_GC_COLLECTING "\" { ret ptr %ctx }\n"
      "define ptr @dup_fn(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @dup_gc(ptr %ctx, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %ctx, ptr %p, ptr null)\n"
      "  ret ptr %ctx\n"
      "}\n"
      "define ptr @pony_alloc_small(ptr %ctx, i32 %i) { ret ptr %ctx }\n"
      "define ptr @valid_pure(ptr %ctx) { ret ptr %ctx }\n"
      "define ptr @valid_pure_noipa(ptr %ctx) { ret ptr %ctx }\n"
      "define ptr @valid_pure_badtype(ptr %ctx) { ret ptr %ctx }\n"
      "define ptr @valid_nonpoll_gc(ptr %ctx, ptr %p) \""
        PONY_ATTR_GC_COLLECTING "\" { ret ptr %ctx }\n"
      "define ptr @valid_nonpoll_noipa_gc(ptr %ctx, ptr %p) \""
        PONY_ATTR_GC_COLLECTING "\" { ret ptr %ctx }\n"
      "define ptr @valid_nonpoll_badtype_gc(ptr %ctx, ptr %p) \""
        PONY_ATTR_GC_COLLECTING "\" { ret ptr %ctx }\n"
      "define ptr @a_ord(ptr %ctx) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @a_gc(ptr %ctx, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" { ret ptr null }\n"
      "define ptr @reaches_unredirected(ptr %ctx) {\n"
      "  %r = call ptr @a_gc(ptr poison, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @reaches_unredirected_gc(ptr %ctx, ptr %p) \""
        PONY_ATTR_GC_COLLECTING "\" {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %ctx, ptr %p, ptr null)\n"
      "  %r = call ptr @a_gc(ptr poison, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @cache_seed_caller(ptr %ctx) {\n"
      "  %r = call ptr @reaches_unredirected_gc(ptr %ctx, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "@pairs = private constant [4 x ptr] ["
      " ptr @a_ord, ptr @a_gc,"
      " ptr @reaches_unredirected, ptr @reaches_unredirected_gc], !"
        PONY_MD_GC_PAIRS " !0\n"
      "!0 = !{}\n");
    auto mod_c = parse_mod(
      "declare ptr @dup_fn(ptr)\n"
      "declare ptr @dup_gc(ptr, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n");
    ASSERT_NO_FATAL_FAILURE(run_prepare(
      {mod_a.get(), mod_b.get(), mod_c.get()}));
    EXPECT_FALSE(mod_b->getFunction("weak_fn")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_FALSE(mod_a->getFunction("weak_fn")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_FALSE(mod_b->getFunction("avail_fn")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_FALSE(mod_a->getFunction("avail_fn")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_FALSE(mod_b->getFunction("noipa_def")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_FALSE(mod_a->getFunction("noipa_def")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_FALSE(mod_b->getFunction("odr_fn")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_FALSE(mod_a->getFunction("odr_fn")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_FALSE(mod_b->getFunction("weak_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_FALSE(mod_a->getFunction("weak_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_FALSE(mod_b->getFunction("avail_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_FALSE(mod_a->getFunction("avail_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_FALSE(mod_b->getFunction("noipa_def_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_FALSE(mod_a->getFunction("noipa_def_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_FALSE(mod_b->getFunction("odr_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_FALSE(mod_a->getFunction("odr_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_FALSE(mod_a->getFunction("dup_fn")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_FALSE(mod_b->getFunction("dup_fn")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_FALSE(mod_c->getFunction("dup_fn")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_FALSE(mod_a->getFunction("dup_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_FALSE(mod_b->getFunction("dup_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_FALSE(mod_c->getFunction("dup_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_FALSE(mod_b->getFunction("pony_alloc_small")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_EQ(mod_b->getFunction("a_gc"),
      call_in(*mod_b, "reaches_unredirected")->getCalledFunction());
    EXPECT_EQ(mod_b->getFunction("reaches_unredirected"),
      call_in(*mod_b, "cache_seed_caller")->getCalledFunction());
    EXPECT_FALSE(mod_b->getFunction("reaches_unredirected")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_FALSE(mod_b->getFunction("a_gc")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_TRUE(mod_b->getFunction("a_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_TRUE(mod_b->getFunction("valid_pure")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_FALSE(mod_a->getFunction("valid_pure")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_TRUE(mod_b->getFunction("valid_pure_noipa")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_FALSE(mod_a->getFunction("valid_pure_noipa")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_TRUE(mod_b->getFunction("valid_pure_badtype")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_FALSE(mod_a->getFunction("valid_pure_badtype")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_FALSE(mod_b->getFunction("valid_nonpoll_gc")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_TRUE(mod_b->getFunction("valid_nonpoll_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_FALSE(mod_a->getFunction("valid_nonpoll_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_TRUE(mod_b->getFunction("valid_nonpoll_noipa_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_FALSE(mod_a->getFunction("valid_nonpoll_noipa_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_TRUE(mod_b->getFunction("valid_nonpoll_badtype_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_FALSE(mod_a->getFunction("valid_nonpoll_badtype_gc")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
  }

  {
    SCOPED_TRACE("non_exact_and_duplicate_same_module_callees");
    auto mod_a = parse_mod(
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define available_externally ptr @avail_alloc(ptr %x) { ret ptr %x }\n"
      "define linkonce_odr ptr @odr_alloc(ptr %x) { ret ptr %x }\n"
      "define ptr @dup_alloc(ptr %x) { ret ptr %x }\n"
      "define available_externally ptr @avail_poll(ptr %x) { ret ptr %x }\n"
      "define available_externally ptr @avail_ext(ptr %x) { ret ptr %x }\n"
      "define linkonce_odr ptr @odr_poll(ptr %x) { ret ptr %x }\n"
      "define ptr @dup_poll(ptr %x) { ret ptr %x }\n"
      "define ptr @a_ord_avail(ptr %x) {\n"
      "  %r = call ptr @avail_alloc(ptr %x)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @a_gc_avail(ptr %x, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %x, ptr %p, ptr null)\n"
      "  %r = call ptr @avail_alloc(ptr %x)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @a_ord_odr(ptr %x) {\n"
      "  %r = call ptr @odr_alloc(ptr %x)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @a_gc_odr(ptr %x, ptr %p) \"" PONY_ATTR_GC_COLLECTING "\" {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %x, ptr %p, ptr null)\n"
      "  %r = call ptr @odr_alloc(ptr %x)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @a_ord_dup(ptr %x) {\n"
      "  %r = call ptr @dup_alloc(ptr %x)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @a_gc_dup(ptr %x, ptr %p) \"" PONY_ATTR_GC_COLLECTING "\" {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %x, ptr %p, ptr null)\n"
      "  %r = call ptr @dup_alloc(ptr %x)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @c_ord_avail(ptr %x) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %x, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @c_gc_avail(ptr %x, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" {\n"
      "  %r = call ptr @avail_poll(ptr %x)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @c_ord_avail_ext(ptr %x) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %x, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @c_gc_avail_ext(ptr %x, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" {\n"
      "  %r = call ptr @avail_ext(ptr %x)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @c_ord_odr(ptr %x) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %x, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @c_gc_odr(ptr %x, ptr %p) \"" PONY_ATTR_GC_COLLECTING "\" {\n"
      "  %r = call ptr @odr_poll(ptr %x)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @c_ord_dup(ptr %x) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %x, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @c_gc_dup(ptr %x, ptr %p) \"" PONY_ATTR_GC_COLLECTING "\" {\n"
      "  %r = call ptr @dup_poll(ptr %x)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @call_a_avail(ptr %x) {\n"
      "  %r = call ptr @a_gc_avail(ptr %x, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @call_a_odr(ptr %x) {\n"
      "  %r = call ptr @a_gc_odr(ptr %x, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @call_a_dup(ptr %x) {\n"
      "  %r = call ptr @a_gc_dup(ptr %x, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @call_c_avail(ptr %x) {\n"
      "  %r = call ptr @c_gc_avail(ptr %x, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @call_c_avail_ext(ptr %x) {\n"
      "  %r = call ptr @c_gc_avail_ext(ptr %x, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @call_c_odr(ptr %x) {\n"
      "  %r = call ptr @c_gc_odr(ptr %x, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @call_c_dup(ptr %x) {\n"
      "  %r = call ptr @c_gc_dup(ptr %x, ptr null)\n"
      "  ret ptr %r\n"
      "}\n"
      "@pairs = private constant [14 x ptr] ["
      " ptr @a_ord_avail, ptr @a_gc_avail,"
      " ptr @a_ord_odr, ptr @a_gc_odr,"
      " ptr @a_ord_dup, ptr @a_gc_dup,"
      " ptr @c_ord_avail, ptr @c_gc_avail,"
      " ptr @c_ord_avail_ext, ptr @c_gc_avail_ext,"
      " ptr @c_ord_odr, ptr @c_gc_odr,"
      " ptr @c_ord_dup, ptr @c_gc_dup], !" PONY_MD_GC_PAIRS " !0\n"
      "!0 = !{}\n");
    auto mod_b = parse_mod(
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define ptr @avail_alloc(ptr %x) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %x, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define linkonce_odr ptr @odr_alloc(ptr %x) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %x, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @dup_alloc(ptr %x) {\n"
      "  %p = call ptr @pony_alloc_small(ptr %x, i32 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "define ptr @avail_poll(ptr %x) {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %x, ptr null, ptr null)\n"
      "  ret ptr %x\n"
      "}\n"
      "define linkonce_odr ptr @odr_poll(ptr %x) {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %x, ptr null, ptr null)\n"
      "  ret ptr %x\n"
      "}\n"
      "define ptr @dup_poll(ptr %x) {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %x, ptr null, ptr null)\n"
      "  ret ptr %x\n"
      "}\n");
    ASSERT_NO_FATAL_FAILURE(run_prepare({mod_a.get(), mod_b.get()}));
    EXPECT_EQ(mod_a->getFunction("a_gc_avail"),
      call_in(*mod_a, "call_a_avail")->getCalledFunction());
    EXPECT_FALSE(mod_a->getFunction("a_ord_avail")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_EQ(mod_a->getFunction("a_gc_odr"),
      call_in(*mod_a, "call_a_odr")->getCalledFunction());
    EXPECT_FALSE(mod_a->getFunction("a_ord_odr")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_EQ(mod_a->getFunction("a_gc_dup"),
      call_in(*mod_a, "call_a_dup")->getCalledFunction());
    EXPECT_FALSE(mod_a->getFunction("a_ord_dup")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_EQ(mod_a->getFunction("c_gc_avail"),
      call_in(*mod_a, "call_c_avail")->getCalledFunction());
    EXPECT_FALSE(mod_a->getFunction("c_gc_avail")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_EQ(mod_a->getFunction("c_gc_avail_ext"),
      call_in(*mod_a, "call_c_avail_ext")->getCalledFunction());
    EXPECT_FALSE(mod_a->getFunction("c_gc_avail_ext")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_EQ(mod_a->getFunction("c_gc_odr"),
      call_in(*mod_a, "call_c_odr")->getCalledFunction());
    EXPECT_FALSE(mod_a->getFunction("c_gc_odr")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
    EXPECT_EQ(mod_a->getFunction("c_gc_dup"),
      call_in(*mod_a, "call_c_dup")->getCalledFunction());
    EXPECT_FALSE(mod_a->getFunction("c_gc_dup")->hasFnAttribute(
      PONY_ATTR_GC_COLLECT_FREE));
  }

  {
    SCOPED_TRACE("early_abi_heap_store_exemption");
    auto mod_a = parse_mod(
      "declare void @abi_gc(ptr, i64, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "declare void @non_abi_gc(ptr, i64, ptr) \"" PONY_ATTR_GC_COLLECTING
      "\"\n"
      "declare void @non_abi_ord(ptr, i64)\n"
      "define void @call_abi(ptr %p, i64 %n) {\n"
      "  call void @abi_gc(ptr %p, i64 %n, ptr null)\n"
      "  ret void\n"
      "}\n"
      "define void @call_non_abi(ptr %p, i64 %n) {\n"
      "  call void @non_abi_gc(ptr %p, i64 %n, ptr null)\n"
      "  ret void\n"
      "}\n");
    auto mod_b = parse_mod(
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "define void @abi_ord(ptr %p, i64 %n) !" PONY_MD_ABI " !0 {\n"
      "  store i64 %n, ptr %p\n"
      "  ret void\n"
      "}\n"
      "define void @abi_gc(ptr %p, i64 %n, ptr %f) \""
        PONY_ATTR_GC_COLLECTING "\" !" PONY_MD_ABI " !0 {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %p, ptr %f, ptr null)\n"
      "  store i64 %n, ptr %p\n"
      "  ret void\n"
      "}\n"
      "define void @non_abi_ord(ptr %p, i64 %n) {\n"
      "  store i64 %n, ptr %p\n"
      "  ret void\n"
      "}\n"
      "define void @non_abi_gc(ptr %p, i64 %n, ptr %f) \""
        PONY_ATTR_GC_COLLECTING "\" {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %p, ptr %f, ptr null)\n"
      "  store i64 %n, ptr %p\n"
      "  ret void\n"
      "}\n"
      "@pairs = private constant [4 x ptr] ["
      " ptr @abi_ord, ptr @abi_gc,"
      " ptr @non_abi_ord, ptr @non_abi_gc], !" PONY_MD_GC_PAIRS " !0\n"
      "!0 = !{}\n");
    ASSERT_NO_FATAL_FAILURE(run_prepare({mod_a.get(), mod_b.get()}));
    auto* abi_decl = mod_a->getFunction("abi_ord");
    ASSERT_NE(nullptr, abi_decl);
    EXPECT_EQ(abi_decl, call_in(*mod_a, "call_abi")->getCalledFunction());
    EXPECT_TRUE(mod_b->getFunction("abi_ord")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_TRUE(abi_decl->hasFnAttribute(PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_EQ(mod_a->getFunction("non_abi_gc"),
      call_in(*mod_a, "call_non_abi")->getCalledFunction());
    EXPECT_FALSE(mod_b->getFunction("non_abi_ord")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
    EXPECT_FALSE(mod_a->getFunction("non_abi_ord")->hasFnAttribute(
      PONY_ATTR_GC_ALLOC_FREE));
  }

  {
    SCOPED_TRACE("duplicate_forwarding_callee_blocks_poison_redirect");
    auto mod_a = parse_mod(
      "declare ptr @ord_gc(ptr, ptr, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "define ptr @caller(ptr %y) {\n"
      "  %r = call ptr @ord_gc(ptr poison, ptr %y, ptr null)\n"
      "  ret ptr %r\n"
      "}\n");
    auto mod_b = parse_mod(
      "define ptr @fwd(ptr noundef %a, ptr %b) { ret ptr %b }\n"
      "define ptr @ord(ptr noundef %a, ptr %b) {\n"
      "  %r = call ptr @fwd(ptr noundef %a, ptr %b)\n"
      "  ret ptr %r\n"
      "}\n"
      "define ptr @ord_gc(ptr %a, ptr %b, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" { ret ptr %b }\n"
      "@pairs = private constant [2 x ptr] [ptr @ord, ptr @ord_gc], !"
        PONY_MD_GC_PAIRS " !0\n"
      "!0 = !{}\n");
    auto mod_c = parse_mod(
      "define ptr @fwd(ptr noundef %a, ptr %b) { ret ptr %a }\n");
    ASSERT_NO_FATAL_FAILURE(run_prepare(
      {mod_a.get(), mod_b.get(), mod_c.get()}));
    EXPECT_EQ(mod_a->getFunction("ord_gc"),
      call_in(*mod_a, "caller")->getCalledFunction());
    EXPECT_TRUE(mod_b->getFunction("fwd")->hasParamAttribute(
      0, llvm::Attribute::NoUndef));
    EXPECT_TRUE(mod_c->getFunction("fwd")->hasParamAttribute(
      0, llvm::Attribute::NoUndef));
  }
}

TEST_F(GcCalls, ThinLtoCrossPackageRedirectAndNativeFrameMap)
{
  llvm::InitializeNativeTarget();
  const llvm::Triple triple(llvm::sys::getProcessTriple());
  std::string error;
  const llvm::Target* target = llvm::TargetRegistry::lookupTarget(triple,
    error);
  ASSERT_NE(nullptr, target) << error;
  std::unique_ptr<llvm::TargetMachine> machine(target->createTargetMachine(
    triple, "", "", llvm::TargetOptions(), std::nullopt));
  ASSERT_NE(nullptr, machine);

  // local_ord allocates a non-escaping object so only post-HeapToStack
  // OptimizeGcCalls can redirect local_gc via ext_pure's
  // PONY_ATTR_GC_ALLOC_FREE stamp.
  const char* caller_ir =
    "%F = type { ptr, ptr, ptr }\n"
    "declare ptr @pony_ctx()\n"
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
    "declare i64 @callee_pure_gc(i64, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
    "declare i64 @callee_poll_gc(ptr, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
    "declare i64 @ext_pure(i64)\n"
    "define private void @trace(ptr %ctx, ptr %f) { ret void }\n"
    "define i64 @caller_pure(i64 %n) {\n"
    "  %r = call i64 @callee_pure_gc(i64 %n, ptr null)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @caller_polls(ptr %parent, ptr %root) {\n"
    "  %frame = alloca %F, align 8\n"
    "  %t = getelementptr %F, ptr %frame, i32 0, i32 1\n"
    "  %r = getelementptr %F, ptr %frame, i32 0, i32 2\n"
    "  store ptr %parent, ptr %frame\n"
    "  store ptr @trace, ptr %t\n"
    "  store ptr %root, ptr %r\n"
    "  %rec = call ptr asm \"\", \"=r,0\"(ptr %frame) \""
      PONY_ATTR_GC_RECORD "\"\n"
    "  %res = call i64 @callee_poll_gc(ptr %root, ptr %rec), !"
      PONY_MD_GC_FRAME " !1\n"
    "  ret i64 %res\n"
    "}\n"
    "define i64 @local_ord(ptr %ctx, i64 %n) noinline {\n"
    "  %obj = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 %n, ptr %obj, align 8\n"
    "  %v = load i64, ptr %obj, align 8\n"
    "  %r = call i64 @ext_pure(i64 %v)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @local_gc(ptr %ctx, i64 %n, ptr %p) noinline \""
      PONY_ATTR_GC_COLLECTING "\" {\n"
    "  %t = call ptr @ponyint_gc_poll(ptr %ctx, ptr %p, ptr null)\n"
    "  %obj = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 %n, ptr %obj, align 8\n"
    "  %v = load i64, ptr %obj, align 8\n"
    "  %r = call i64 @ext_pure(i64 %v)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @caller_same_pkg(ptr %ctx, i64 %n) {\n"
    "  %r = call i64 @local_gc(ptr %ctx, i64 %n, ptr null)\n"
    "  ret i64 %r\n"
    "}\n"
    "@local_pairs = private constant [2 x ptr] [ptr @local_ord, ptr @local_gc],"
    " !" PONY_MD_GC_PAIRS " !0\n"
    "@llvm.compiler.used = appending global [1 x ptr] [ptr @local_pairs],"
    " section \"llvm.metadata\"\n"
    "!0 = !{}\n"
    "!1 = !{ptr @trace, i32 3}\n"
    "!llvm.module.flags = !{!2}\n"
    "!2 = !{i32 7, !\"" PONY_MODULE_FLAG_MIDBEHAVIOR_GC "\", i32 1}\n";

  const char* callee_ir =
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
    "declare void @sink(ptr)\n"
    "define i64 @callee_pure(i64 %n) noinline {\n"
    "  %r = add i64 %n, 1\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @callee_pure_gc(i64 %n, ptr %p) noinline \""
      PONY_ATTR_GC_COLLECTING "\" {\n"
    "  %t = call ptr @ponyint_gc_poll(ptr null, ptr %p, ptr null)\n"
    "  %r = add i64 %n, 1\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @callee_poll(ptr %ctx) noinline {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @sink(ptr %p)\n"
    "  ret i64 7\n"
    "}\n"
    "define i64 @callee_poll_gc(ptr %ctx, ptr %parent) noinline \""
      PONY_ATTR_GC_COLLECTING "\" {\n"
    "  %t = call ptr @ponyint_gc_poll(ptr %ctx, ptr %parent, ptr null)\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @sink(ptr %p)\n"
    "  ret i64 7\n"
    "}\n"
    "define i64 @ext_pure(i64 %n) noinline {\n"
    "  %r = mul i64 %n, 3\n"
    "  ret i64 %r\n"
    "}\n"
    "@callee_pairs = private constant [4 x ptr] ["
    " ptr @callee_pure, ptr @callee_pure_gc,"
    " ptr @callee_poll, ptr @callee_poll_gc], !" PONY_MD_GC_PAIRS " !0\n"
    "@llvm.compiler.used = appending global [1 x ptr] [ptr @callee_pairs],"
    " section \"llvm.metadata\"\n"
    "!0 = !{}\n"
    "!llvm.module.flags = !{!1}\n"
    "!1 = !{i32 7, !\"" PONY_MODULE_FLAG_MIDBEHAVIOR_GC "\", i32 1}\n";

  llvm::SMDiagnostic diag;
  auto m0 = llvm::parseAssemblyString(caller_ir, diag, ctx);
  ASSERT_NE(nullptr, m0) << diag.getMessage().str();
  auto m1 = llvm::parseAssemblyString(callee_ir, diag, ctx);
  ASSERT_NE(nullptr, m1) << diag.getMessage().str();
  std::vector<llvm::Module*> mods{m0.get(), m1.get()};
  for(llvm::Module* m : mods)
  {
    m->setTargetTriple(triple);
    m->setDataLayout(machine->createDataLayout());
  }
  LLVMModuleRef raw[2] = {llvm::wrap(m0.get()), llvm::wrap(m1.get())};
  gensplit_prepare_gc_modules(raw, 2);
  ASSERT_FALSE(llvm::verifyModule(*m0, &llvm::errs()));
  ASSERT_FALSE(llvm::verifyModule(*m1, &llvm::errs()));

  auto* pre_same_call = llvm::dyn_cast<llvm::CallInst>(
    &m0->getFunction("caller_same_pkg")->getEntryBlock().front());
  ASSERT_NE(nullptr, pre_same_call);
  EXPECT_EQ(m0->getFunction("local_gc"), pre_same_call->getCalledFunction());
  EXPECT_FALSE(m0->getFunction("callee_poll_gc")->hasFnAttribute(
    PONY_ATTR_GC_COLLECT_FREE));
  EXPECT_FALSE(m1->getFunction("callee_poll_gc")->hasFnAttribute(
    PONY_ATTR_GC_COLLECT_FREE));

  std::vector<std::string> names{"caller_mod", "callee_mod"};
  std::vector<std::string> bitcode;
  for(size_t i = 0; i < mods.size(); i++)
  {
    mods[i]->setSourceFileName(names[i]);
    llvm::AssignGUIDPass::runOnModule(*mods[i]);
    llvm::ProfileSummaryInfo profile(*mods[i]);
    llvm::ModuleSummaryIndex index =
      llvm::buildModuleSummaryIndex(*mods[i], nullptr, &profile);
    std::string text;
    llvm::raw_string_ostream out(text);
    llvm::WriteBitcodeToFile(*mods[i], out, false, &index, true);
    bitcode.push_back(std::move(text));
  }

  bool checked_caller_mod = false;
  llvm::lto::Config config;
  config.OptLevel = 3;
  config.PostOptModuleHook = [&](unsigned, const llvm::Module& optimized)
  {
    if(const auto* caller_pure = optimized.getFunction("caller_pure"))
    {
      if(!caller_pure->isDeclaration())
      {
        checked_caller_mod = true;
        bool saw_pure_ord = false;
        for(const auto& bb : *caller_pure)
          for(const auto& inst : bb)
            if(const auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
              if(const auto* callee = call->getCalledFunction())
              {
                EXPECT_NE("callee_pure_gc", callee->getName());
                if(callee->getName() == "callee_pure")
                  saw_pure_ord = true;
              }
        EXPECT_TRUE(saw_pure_ord);

        const auto* caller_same = optimized.getFunction("caller_same_pkg");
        EXPECT_NE(nullptr, caller_same);
        if(caller_same != nullptr)
        {
          bool saw_local_ord = false;
          for(const auto& bb : *caller_same)
            for(const auto& inst : bb)
              if(const auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
                if(const auto* callee = call->getCalledFunction())
                {
                  EXPECT_NE("local_gc", callee->getName());
                  if(callee->getName() == "local_ord")
                    saw_local_ord = true;
                }
          EXPECT_TRUE(saw_local_ord);
        }

        if(triple.getArch() == llvm::Triple::x86_64 && triple.isOSLinux() &&
          optimized.getDataLayout().getPointerSize() == sizeof(uint64_t))
        {
          const auto* caller_polls = optimized.getFunction("caller_polls");
          EXPECT_NE(nullptr, caller_polls);
          if(caller_polls != nullptr)
          {
            EXPECT_TRUE(caller_polls->hasGC());
            bool saw_mapped_poll = false;
            for(const auto& bb : *caller_polls)
              for(const auto& inst : bb)
                if(const auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
                  if(const auto* callee = call->getCalledFunction())
                    if(callee->getName() == "callee_poll_gc" &&
                      call->getOperandBundle("deopt").has_value())
                      saw_mapped_poll = true;
            EXPECT_TRUE(saw_mapped_poll);
          }
        }
      }
    }
    return false;
  };
  llvm::lto::LTO lto(std::move(config),
    llvm::lto::createInProcessThinBackend(
      llvm::heavyweight_hardware_concurrency(1)));
  for(size_t i = 0; i < bitcode.size(); i++)
  {
    auto input = llvm::lto::InputFile::create(
      llvm::MemoryBufferRef(bitcode[i], names[i]));
    ASSERT_TRUE(bool(input)) << llvm::toString(input.takeError());
    std::vector<llvm::lto::SymbolResolution> resolutions;
    for(const llvm::lto::InputFile::Symbol& symbol : (*input)->symbols())
    {
      llvm::lto::SymbolResolution resolution;
      resolution.Prevailing = !symbol.isUndefined();
      resolution.VisibleToRegularObj = true;
      resolutions.push_back(resolution);
    }
    llvm::Error added = lto.add(std::move(*input), resolutions);
    ASSERT_FALSE(bool(added)) << llvm::toString(std::move(added));
  }
  llvm::Error ran = lto.run([](unsigned, const llvm::Twine&)
    -> llvm::Expected<std::unique_ptr<llvm::CachedFileStream>>
    {
      return std::make_unique<llvm::CachedFileStream>(
        std::make_unique<llvm::raw_null_ostream>());
    });
  ASSERT_FALSE(bool(ran)) << llvm::toString(std::move(ran));
  EXPECT_TRUE(checked_caller_mod);
}

TEST_F(GcCalls, LowerGcMapsSharesTraceAndDeduplicatesLayouts)
{
  auto count_compiler_used_refs = [](llvm::Module& m, llvm::Function* target)
  {
    size_t count = 0;
    auto* used = m.getGlobalVariable("llvm.compiler.used");
    if(used == nullptr || !used->hasInitializer())
      return count;
    auto* arr = llvm::dyn_cast<llvm::ConstantArray>(used->getInitializer());
    if(arr == nullptr)
      return count;
    for(unsigned i = 0; i < arr->getNumOperands(); i++)
    {
      if(arr->getOperand(i)->stripPointerCasts() == target)
        count++;
    }
    return count;
  };

  {
    SCOPED_TRACE("shared_trace_same_and_cross_function");
    ASSERT_NO_FATAL_FAILURE(parse(
      "target triple = \"x86_64-unknown-linux-gnu\"\n"
      "%F = type { ptr, ptr, ptr }\n"
      "!1 = !{ptr @gc_trace_frame, i32 3}\n"
      "declare void @trace_obj(ptr, ptr)\n"
      "declare i64 @collect(ptr, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "define private void @gc_trace_frame(ptr %ctx, ptr %f) unnamed_addr {\n"
      "  %slot = getelementptr inbounds %F, ptr %f, i32 0, i32 2\n"
      "  %v = load ptr, ptr %slot\n"
      "  call void @trace_obj(ptr %ctx, ptr %v)\n"
      "  ret void\n"
      "}\n"
      "define void @caller1(ptr %parent, ptr %r1, ptr %r2) {\n"
      "  %f1 = alloca %F\n"
      "  %t1 = getelementptr %F, ptr %f1, i32 0, i32 1\n"
      "  %p1 = getelementptr %F, ptr %f1, i32 0, i32 2\n"
      "  store ptr %parent, ptr %f1\n"
      "  store ptr @gc_trace_frame, ptr %t1\n"
      "  store ptr %r1, ptr %p1\n"
      "  %id1 = call ptr asm \"\", \"=r,0\"(ptr %f1) \""
        PONY_ATTR_GC_RECORD "\"\n"
      "  %x1 = call i64 @collect(ptr %r1, ptr %id1), !"
        PONY_MD_GC_FRAME " !1\n"
      "  %f2 = alloca %F\n"
      "  %t2 = getelementptr %F, ptr %f2, i32 0, i32 1\n"
      "  %p2 = getelementptr %F, ptr %f2, i32 0, i32 2\n"
      "  store ptr %parent, ptr %f2\n"
      "  store ptr @gc_trace_frame, ptr %t2\n"
      "  store ptr %r2, ptr %p2\n"
      "  %id2 = call ptr asm \"\", \"=r,0\"(ptr %f2) \""
        PONY_ATTR_GC_RECORD "\"\n"
      "  %x2 = call i64 @collect(ptr %r2, ptr %id2), !"
        PONY_MD_GC_FRAME " !1\n"
      "  ret void\n"
      "}\n"
      "define void @caller2(ptr %parent, ptr %r) {\n"
      "  %f = alloca %F\n"
      "  %t = getelementptr %F, ptr %f, i32 0, i32 1\n"
      "  %p = getelementptr %F, ptr %f, i32 0, i32 2\n"
      "  store ptr %parent, ptr %f\n"
      "  store ptr @gc_trace_frame, ptr %t\n"
      "  store ptr %r, ptr %p\n"
      "  %id = call ptr asm \"\", \"=r,0\"(ptr %f) \""
        PONY_ATTR_GC_RECORD "\"\n"
      "  %x = call i64 @collect(ptr %r, ptr %id), !"
        PONY_MD_GC_FRAME " !1\n"
      "  ret void\n"
      "}\n", ""));
    Analyses analyses;
    pony::LowerGcMaps().run(*module, analyses.modules);
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

    EXPECT_TRUE(module->getFunction("caller1")->hasGC());
    EXPECT_TRUE(module->getFunction("caller2")->hasGC());
    auto* layouts = module->getNamedMetadata("pony.gc.layouts");
    ASSERT_NE(nullptr, layouts);
    EXPECT_EQ(1u, layouts->getNumOperands());
    auto* trace = module->getFunction("gc_trace_frame");
    ASSERT_NE(nullptr, trace);
    EXPECT_EQ(1u, count_compiler_used_refs(*module, trace));

    size_t mapped_calls = 0;
    for(auto* user : module->getFunction("collect")->users())
    {
      if(auto* call = llvm::dyn_cast<llvm::CallInst>(user))
      {
        EXPECT_TRUE(call->getOperandBundle("deopt").has_value());
        EXPECT_EQ("1", call->getFnAttr("statepoint-id").getValueAsString());
        mapped_calls++;
      }
    }
    EXPECT_EQ(3u, mapped_calls);
  }

  {
    SCOPED_TRACE("merge_functions_rauw_distinct_mdtuples");
    ASSERT_NO_FATAL_FAILURE(parse(
      "target triple = \"x86_64-unknown-linux-gnu\"\n"
      "%F = type { ptr, ptr, ptr }\n"
      "!1 = !{ptr @gc_trace_frame, i32 3}\n"
      "!2 = !{ptr @gc_trace_frame.1, i32 3}\n"
      "declare void @trace_obj(ptr, ptr)\n"
      "declare i64 @collect(ptr, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "define private void @gc_trace_frame(ptr %ctx, ptr %f) unnamed_addr {\n"
      "  %slot = getelementptr inbounds %F, ptr %f, i32 0, i32 2\n"
      "  %v = load ptr, ptr %slot\n"
      "  call void @trace_obj(ptr %ctx, ptr %v)\n"
      "  call void @trace_obj(ptr %ctx, ptr %v)\n"
      "  ret void\n"
      "}\n"
      "define private void @gc_trace_frame.1("
      "ptr %ctx, ptr %f) unnamed_addr {\n"
      "  %slot = getelementptr inbounds %F, ptr %f, i32 0, i32 2\n"
      "  %v = load ptr, ptr %slot\n"
      "  call void @trace_obj(ptr %ctx, ptr %v)\n"
      "  call void @trace_obj(ptr %ctx, ptr %v)\n"
      "  ret void\n"
      "}\n"
      "define void @caller(ptr %parent, ptr %r1, ptr %r2) {\n"
      "  %f1 = alloca %F\n"
      "  %t1 = getelementptr %F, ptr %f1, i32 0, i32 1\n"
      "  %p1 = getelementptr %F, ptr %f1, i32 0, i32 2\n"
      "  store ptr %parent, ptr %f1\n"
      "  store ptr @gc_trace_frame, ptr %t1\n"
      "  store ptr %r1, ptr %p1\n"
      "  %id1 = call ptr asm \"\", \"=r,0\"(ptr %f1) \""
        PONY_ATTR_GC_RECORD "\"\n"
      "  %x1 = call i64 @collect(ptr %r1, ptr %id1), !"
        PONY_MD_GC_FRAME " !1\n"
      "  %f2 = alloca %F\n"
      "  %t2 = getelementptr %F, ptr %f2, i32 0, i32 1\n"
      "  %p2 = getelementptr %F, ptr %f2, i32 0, i32 2\n"
      "  store ptr %parent, ptr %f2\n"
      "  store ptr @gc_trace_frame.1, ptr %t2\n"
      "  store ptr %r2, ptr %p2\n"
      "  %id2 = call ptr asm \"\", \"=r,0\"(ptr %f2) \""
        PONY_ATTR_GC_RECORD "\"\n"
      "  %x2 = call i64 @collect(ptr %r2, ptr %id2), !"
        PONY_MD_GC_FRAME " !2\n"
      "  ret void\n"
      "}\n", ""));

    Analyses analyses;
    llvm::MergeFunctionsPass().run(*module, analyses.modules);
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

    llvm::Function* survivor = nullptr;
    size_t trace_defs = 0;
    for(auto& fn : *module)
    {
      if(!fn.isDeclaration() && fn.getName().starts_with("gc_trace_frame"))
      {
        survivor = &fn;
        trace_defs++;
      }
    }
    ASSERT_EQ(1u, trace_defs);
    ASSERT_NE(nullptr, survivor);

    llvm::SmallVector<llvm::MDNode*, 2> frame_mds;
    for(auto& bb : *module->getFunction("caller"))
      for(auto& inst : bb)
        if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
          if(auto* md = call->getMetadata(PONY_MD_GC_FRAME))
            frame_mds.push_back(md);
    ASSERT_EQ(2u, frame_mds.size());
    EXPECT_NE(frame_mds[0], frame_mds[1]);
    EXPECT_EQ(survivor,
      llvm::mdconst::dyn_extract_or_null<llvm::Function>(
        frame_mds[0]->getOperand(0)));
    EXPECT_EQ(survivor,
      llvm::mdconst::dyn_extract_or_null<llvm::Function>(
        frame_mds[1]->getOperand(0)));

    pony::LowerGcMaps().run(*module, analyses.modules);
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_TRUE(module->getFunction("caller")->hasGC());
    auto* layouts = module->getNamedMetadata("pony.gc.layouts");
    ASSERT_NE(nullptr, layouts);
    EXPECT_EQ(1u, layouts->getNumOperands());
    EXPECT_EQ(1u, count_compiler_used_refs(*module, survivor));

    size_t mapped_calls = 0;
    for(auto* user : module->getFunction("collect")->users())
    {
      if(auto* call = llvm::dyn_cast<llvm::CallInst>(user))
      {
        EXPECT_TRUE(call->getOperandBundle("deopt").has_value());
        EXPECT_EQ("1", call->getFnAttr("statepoint-id").getValueAsString());
        mapped_calls++;
      }
    }
    EXPECT_EQ(2u, mapped_calls);
  }

  {
    SCOPED_TRACE("distinct_layouts_and_preexisting_metadata");
    ASSERT_NO_FATAL_FAILURE(parse(
      "target triple = \"x86_64-unknown-linux-gnu\"\n"
      "%F1 = type { ptr, ptr, ptr }\n"
      "%F2 = type { ptr, ptr, ptr, ptr }\n"
      "!pony.gc.layouts = !{!1}\n"
      "!1 = !{ptr @gc_trace_frame, i32 3}\n"
      "!2 = !{ptr @gc_trace_frame, i32 4}\n"
      "!3 = !{ptr @gc_trace_frame.other, i32 3}\n"
      "declare void @trace_obj(ptr, ptr)\n"
      "declare i64 @collect(ptr, ptr) \"" PONY_ATTR_GC_COLLECTING "\"\n"
      "define private void @gc_trace_frame(ptr %ctx, ptr %f) unnamed_addr {\n"
      "  ret void\n"
      "}\n"
      "define private void @gc_trace_frame.other("
      "ptr %ctx, ptr %f) unnamed_addr {\n"
      "  ret void\n"
      "}\n"
      "define void @caller(ptr %parent, ptr %r1, ptr %r2) {\n"
      "  %f1 = alloca %F1\n"
      "  %t1 = getelementptr %F1, ptr %f1, i32 0, i32 1\n"
      "  %p1 = getelementptr %F1, ptr %f1, i32 0, i32 2\n"
      "  store ptr %parent, ptr %f1\n"
      "  store ptr @gc_trace_frame, ptr %t1\n"
      "  store ptr %r1, ptr %p1\n"
      "  %id1 = call ptr asm \"\", \"=r,0\"(ptr %f1) \""
        PONY_ATTR_GC_RECORD "\"\n"
      "  %x1 = call i64 @collect(ptr %r1, ptr %id1), !"
        PONY_MD_GC_FRAME " !1\n"
      "  %f2 = alloca %F2\n"
      "  %t2 = getelementptr %F2, ptr %f2, i32 0, i32 1\n"
      "  %p2a = getelementptr %F2, ptr %f2, i32 0, i32 2\n"
      "  %p2b = getelementptr %F2, ptr %f2, i32 0, i32 3\n"
      "  store ptr %parent, ptr %f2\n"
      "  store ptr @gc_trace_frame, ptr %t2\n"
      "  store ptr %r1, ptr %p2a\n"
      "  store ptr %r2, ptr %p2b\n"
      "  %id2 = call ptr asm \"\", \"=r,0\"(ptr %f2) \""
        PONY_ATTR_GC_RECORD "\"\n"
      "  %x2 = call i64 @collect(ptr %r1, ptr %id2), !"
        PONY_MD_GC_FRAME " !2\n"
      "  %f3 = alloca %F1\n"
      "  %t3 = getelementptr %F1, ptr %f3, i32 0, i32 1\n"
      "  %p3 = getelementptr %F1, ptr %f3, i32 0, i32 2\n"
      "  store ptr %parent, ptr %f3\n"
      "  store ptr @gc_trace_frame.other, ptr %t3\n"
      "  store ptr %r2, ptr %p3\n"
      "  %id3 = call ptr asm \"\", \"=r,0\"(ptr %f3) \""
        PONY_ATTR_GC_RECORD "\"\n"
      "  %x3 = call i64 @collect(ptr %r2, ptr %id3), !"
        PONY_MD_GC_FRAME " !3\n"
      "  ret void\n"
      "}\n", ""));
    Analyses analyses;
    pony::LowerGcMaps().run(*module, analyses.modules);
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

    auto* layouts = module->getNamedMetadata("pony.gc.layouts");
    ASSERT_NE(nullptr, layouts);
    EXPECT_EQ(3u, layouts->getNumOperands());
    EXPECT_EQ(1u, count_compiler_used_refs(*module,
      module->getFunction("gc_trace_frame")));
    EXPECT_EQ(1u, count_compiler_used_refs(*module,
      module->getFunction("gc_trace_frame.other")));

    llvm::SmallVector<std::string, 3> ids;
    for(auto& bb : *module->getFunction("caller"))
      for(auto& inst : bb)
        if(auto* call = llvm::dyn_cast<llvm::CallInst>(&inst))
          if(call->getCalledFunction() == module->getFunction("collect"))
          {
            EXPECT_TRUE(call->getOperandBundle("deopt").has_value());
            ids.push_back(
              call->getFnAttr("statepoint-id").getValueAsString().str());
          }
    ASSERT_EQ(3u, ids.size());
    EXPECT_EQ("1", ids[0]);
    EXPECT_EQ("2", ids[1]);
    EXPECT_EQ("3", ids[2]);
  }
}

TEST_F(GcCalls, DeadFrameCleanupSharesTraceAcrossPartialAndFullRedirect)
{
  auto build_ir = [](bool second_allocates) -> std::string
  {
    std::string second_body = second_allocates
      ? "  %q = call ptr @pony_alloc_small(ptr %x, i32 0)\n  ret i64 1\n"
      : "  ret i64 1\n";
    return
      "%F = type { ptr, ptr, ptr }\n"
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
      "declare void @trace_obj(ptr, ptr)\n"
      "define private void @gc_trace_frame(ptr %ctx, ptr %f) unnamed_addr {\n"
      "  %slot = getelementptr inbounds %F, ptr %f, i32 0, i32 2\n"
      "  %v = load ptr, ptr %slot\n"
      "  call void @trace_obj(ptr %ctx, ptr %v)\n"
      "  ret void\n"
      "}\n"
      "define i64 @first(ptr %x) { ret i64 0 }\n"
      "define i64 @first_gc(ptr %x, ptr %p) \"" PONY_ATTR_GC_COLLECTING "\" {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %x, ptr %p, ptr null)\n"
      "  ret i64 0\n"
      "}\n"
      "define i64 @second(ptr %x) {\n" + second_body + "}\n"
      "define i64 @second_gc(ptr %x, ptr %p) \"" PONY_ATTR_GC_COLLECTING
      "\" {\n"
      "  %t = call ptr @ponyint_gc_poll(ptr %x, ptr %p, ptr null)\n" +
      second_body +
      "}\n"
      "define i64 @caller(ptr %parent, ptr %r) {\n"
      "  %f1 = alloca %F\n"
      "  %t1 = getelementptr %F, ptr %f1, i32 0, i32 1\n"
      "  %p1 = getelementptr %F, ptr %f1, i32 0, i32 2\n"
      "  store ptr %parent, ptr %f1\n"
      "  store ptr @gc_trace_frame, ptr %t1\n"
      "  store ptr %r, ptr %p1\n"
      "  %a = call i64 @first_gc(ptr %r, ptr %f1)\n"
      "  %f2 = alloca %F\n"
      "  %t2 = getelementptr %F, ptr %f2, i32 0, i32 1\n"
      "  %p2 = getelementptr %F, ptr %f2, i32 0, i32 2\n"
      "  store ptr %parent, ptr %f2\n"
      "  store ptr @gc_trace_frame, ptr %t2\n"
      "  store ptr %r, ptr %p2\n"
      "  %b = call i64 @second_gc(ptr %r, ptr %f2)\n"
      "  %s = add i64 %a, %b\n"
      "  ret i64 %s\n"
      "}\n"
      "@pairs = private constant [4 x ptr] ["
      " ptr @first, ptr @first_gc, ptr @second, ptr @second_gc], !"
        PONY_MD_GC_PAIRS " !0\n"
      "!0 = !{}\n";
  };

  {
    SCOPED_TRACE("partial_redirect_keeps_shared_trace");
    ASSERT_NO_FATAL_FAILURE(parse(build_ir(true), ""));
    Analyses analyses;
    pony::OptimizeGcCalls(true).run(*module, analyses.modules);
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    auto* trace = module->getFunction("gc_trace_frame");
    ASSERT_NE(nullptr, trace);
    EXPECT_EQ(1u, trace->getNumUses());
    bool called_first = false;
    bool called_second_gc = false;
    for(auto& bb : *module->getFunction("caller"))
      for(auto& inst : bb)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(auto* callee = call->getCalledFunction())
          {
            EXPECT_NE("first_gc", callee->getName());
            called_first |= (callee->getName() == "first");
            called_second_gc |= (callee->getName() == "second_gc");
          }
    EXPECT_TRUE(called_first);
    EXPECT_TRUE(called_second_gc);
  }

  {
    SCOPED_TRACE("full_redirect_erases_shared_trace");
    ASSERT_NO_FATAL_FAILURE(parse(build_ir(false), ""));
    Analyses analyses;
    pony::OptimizeGcCalls(true).run(*module, analyses.modules);
    ASSERT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_EQ(nullptr, module->getFunction("gc_trace_frame"));
  }
}
}
