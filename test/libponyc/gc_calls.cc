#include <gtest/gtest.h>

#include "llvm_config_begin.h"
#include <gc_calls.h>
#include <lto_attributes.h>
#include <lto_metadata.h>
#include <llvm/AsmParser/Parser.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Module.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Transforms/IPO/DeadArgumentElimination.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Support/SourceMgr.h>
#include "llvm_config_end.h"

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
      ASSERT_NO_FATAL_FAILURE(optimize_with_caller(work,
        "%r = call ptr @work(ptr %a, ptr %b)\n  ret ptr %r",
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
      "define ptr @work(ptr %a, ptr %b) !" PONY_MD_ABI " !0 {\n"
      "  store ptr %a, ptr %b\n  ret ptr %a\n}",
      "%r = call ptr @work(ptr %a, ptr %b)\n  ret ptr %r",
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
        std::string("define ptr @work(ptr %a, ptr %b) !" PONY_MD_ABI " !0 {\n"
        "  ") + intrinsic + "\n  ret ptr %a\n}",
        "%r = call ptr @work(ptr %a, ptr %b)\n  ret ptr %r",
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
        std::string("define ptr @work(ptr %a, ptr %b) {\n  ") + intrinsic +
        "\n  ret ptr %a\n}",
        "%r = call ptr @work(ptr %a, ptr %b)\n  ret ptr %r",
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
          "declare void @ponyint_gc_native_store(ptr)\n"
          "declare ptr @pony_alloc_small(ptr, i32)\n"
          "define ptr @work(ptr %a, ptr %b) !" PONY_MD_ABI " !0 {\n  " + body +
          "\n  ret ptr %a\n}",
          "%r = call ptr @work(ptr %a, ptr %b)\n  ret ptr %r",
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
      "define ptr @work(ptr %a, ptr %b) {\n"
      "  %slot = alloca i64\n"
      "  call void @llvm.memcpy.p0.p0.i64(ptr %slot, ptr %a, i64 8,"
      " i1 false)\n"
      "  %p = load ptr, ptr %slot\n  ret ptr %p\n}",
      "%r = call ptr @work(ptr %a, ptr %b)\n  ret ptr %r",
      "ptr %x, ptr %y", early));
    EXPECT_EQ(module->getFunction("work"), callee_of_caller());
  }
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
    declare ptr @ponyint_gc_poll(ptr, ptr)
    define ptr @work(ptr %ctx, ptr %parent) {
      %frame = call ptr @id_gc(ptr %parent, ptr %parent)
      %p = call ptr @ponyint_gc_poll(ptr %ctx, ptr %frame)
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

TEST_F(GcCalls, BorrowCleanupKeepsUntaggedInlineAssembly)
{
  ASSERT_NO_FATAL_FAILURE(optimize_module(R"(
    define ptr @work(ptr %p) {
      %root = call ptr asm sideeffect "", "=r,0"(ptr %p), !)"
        PONY_MD_GC_BORROW R"( !0
      %frame = call ptr asm sideeffect "", "=r,0"(ptr %root)
      ret ptr %frame
    }
    !0 = !{}
    !llvm.module.flags = !{!1}
    !1 = !{i32 7, !")" PONY_MODULE_FLAG_MIDBEHAVIOR_GC R"(", i32 1}
  )", false, ""));
  auto* work = module->getFunction("work");
  auto* call = llvm::dyn_cast<llvm::CallInst>(&work->getEntryBlock().front());
  ASSERT_NE(nullptr, call);
  EXPECT_FALSE(call->hasMetadata(PONY_MD_GC_BORROW));
  EXPECT_EQ(work->getArg(0), call->getArgOperand(0));
  EXPECT_EQ(work->getEntryBlock().getTerminator(), call->getNextNode());
}

TEST_F(GcCalls, NativeMapRequiresTheActualTracerAndAnUnaliasedRecord)
{
  for(const std::string mode : {"mapped", "different tracer", "escaped",
    "stack arguments", "aggregate return", "aggregate caller",
    "poison parent", "six arguments", "seven arguments"})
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
      "store ptr %root, ptr %r\n" + escape +
      "%id = call ptr asm \"\", \"=r,0\"(ptr %frame)\n"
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
}
