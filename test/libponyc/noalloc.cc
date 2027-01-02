#include <gtest/gtest.h>
#include <platform.h>
#include <lto_attributes.h>
#include <lto_metadata.h>
#include <new_object_checks.h>

#include <codegen/genopt.h>
#include <codegen/gensplit.h>
#include <fold_tag_tests.h>
#include <gc_calls.h>
#include <heap_to_stack.h>
#include <imported_constants.h>
#include <noalloc_check.h>
#include <noalloc_records.h>
#include <type/subtype.h>

#include "util.h"

#include "llvm_config_begin.h"

#include <llvm/Bitcode/BitcodeReader.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/ModuleSummaryIndex.h>
#include <llvm/IR/ValueSymbolTable.h>
#include <llvm/IR/Verifier.h>
#include <llvm/IR/Module.h>
#include <llvm/AsmParser/Parser.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/IR/DiagnosticInfo.h>
#include <llvm/IR/DiagnosticPrinter.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Transforms/IPO/AlwaysInliner.h>
#include <llvm/Transforms/IPO/ElimAvailExtern.h>
#include <llvm/Transforms/IPO/GlobalDCE.h>
#include <llvm/Transforms/IPO/Inliner.h>
#include <llvm/Transforms/InstCombine/InstCombine.h>
#include <llvm/Transforms/Scalar/SimplifyCFG.h>
#include <llvm/Analysis/AliasAnalysis.h>
#include <llvm/Analysis/CGSCCPassManager.h>
#include <llvm/Analysis/InstructionSimplify.h>

#include "llvm_config_end.h"

#include <algorithm>
#include <filesystem>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#define TEST_COMPILE(src) DO(test_compile(src, "ir"))
#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "expr", errs)); }

// --- Syntax tests ---

class NoAllocSyntaxTest : public PassTest
{};

TEST_F(NoAllocSyntaxTest, NoAllocOnFun)
{
  const char* src =
    "class C\n"
    "  fun \\noalloc\\ f(): U32 => 42\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "syntax"));
}

TEST_F(NoAllocSyntaxTest, NoAllocOnBe)
{
  const char* src =
    "actor A\n"
    "  be \\noalloc\\ handle() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "syntax"));
}

TEST_F(NoAllocSyntaxTest, NoAllocOnNew)
{
  const char* src =
    "class C\n"
    "  new \\noalloc\\ create() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "syntax"));
}

TEST_F(NoAllocSyntaxTest, NoAllocOnClassError)
{
  const char* src =
    "class \\noalloc\\ C\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "a 'noalloc' annotation can only appear on a method declaration",
    NULL
  };

  DO(test_expected_errors(src, "syntax", errs));
}

// --- FFI and bare lambda restriction tests ---

class NoAllocOpaqueCallTest : public PassTest
{};

TEST_F(NoAllocOpaqueCallTest, NoAllocWithFFICallError)
{
  const char* src =
    "use @pony_os_errno[I32]()\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ check(): I32 =>\n"
    "    @pony_os_errno()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot contain an FFI call");
}

TEST_F(NoAllocOpaqueCallTest, NonNoAllocWithFFICall)
{
  const char* src =
    "use @pony_os_errno[I32]()\n"
    "\n"
    "class C\n"
    "  fun check(): I32 =>\n"
    "    @pony_os_errno()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

TEST_F(NoAllocOpaqueCallTest, NoAllocWithBareLambdaCallError)
{
  const char* src =
    "class C\n"
    "  fun \\noalloc\\ go(f: @{(U32): U32}): U32 =>\n"
    "    f(42)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot call a bare lambda");
}

TEST_F(NoAllocOpaqueCallTest, NonNoAllocWithBareLambdaCall)
{
  const char* src =
    "class C\n"
    "  fun go(f: @{(U32): U32}): U32 =>\n"
    "    f(42)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

// A bare method called through an ordinary receiver runs known code, so it
// isn't a bare lambda call. See ponylang/ponyc#7336.
TEST_F(NoAllocOpaqueCallTest, NoAllocWithDirectBareMethodCall)
{
  const char* src =
    "primitive P\n"
    "  fun @add(a: U64, b: U64): U64 => a + b\n"
    "  fun \\noalloc\\ f(): U64 => P.add(1, 2)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

TEST_F(NoAllocOpaqueCallTest, NoAllocWithBareMethodCallOnLocal)
{
  const char* src =
    "primitive P\n"
    "  fun @add(a: U64, b: U64): U64 => a + b\n"
    "  fun \\noalloc\\ f(): U64 =>\n"
    "    let p = P\n"
    "    p.add(1, 2)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

TEST_F(NoAllocOpaqueCallTest, NoAllocWithAliasedBareLambdaCallError)
{
  const char* src =
    "type F is @{(U32): U32}\n"
    "class C\n"
    "  fun \\noalloc\\ go(f: F): U32 =>\n"
    "    f(42)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot call a bare lambda");
}

TEST_F(NoAllocOpaqueCallTest, NoAllocWithBareLambdaFieldCallError)
{
  const char* src =
    "class C\n"
    "  let _f: @{(U32): U32}\n"
    "  new create(f: @{(U32): U32}) => _f = f\n"
    "  fun \\noalloc\\ go(): U32 =>\n"
    "    _f(42)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot call a bare lambda");
}

TEST_F(NoAllocOpaqueCallTest, NoAllocCallsNoAllocBareTraitMethod)
{
  // A bare method on a trait receiver gets the virtual call check.
  const char* src =
    "trait T\n"
    "  fun \\noalloc\\ @add(a: U64, b: U64): U64\n"
    "class C is T\n"
    "  fun \\noalloc\\ @add(a: U64, b: U64): U64 => a + b\n"
    "primitive Q\n"
    "  fun \\noalloc\\ f(t: T): U64 => t.add(1, 2)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

TEST_F(NoAllocOpaqueCallTest, NoAllocCallsNonNoAllocBareTraitMethodError)
{
  const char* src =
    "trait T\n"
    "  fun @add(a: U64, b: U64): U64\n"
    "class C is T\n"
    "  fun @add(a: U64, b: U64): U64 => a + b\n"
    "primitive Q\n"
    "  fun \\noalloc\\ f(t: T): U64 => t.add(1, 2)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method");
}

// A call that isn't allowed in a noalloc method, and its error.
struct opaque_call_t
{
  const char* call;
  const char* error;
};

static const opaque_call_t opaque_calls[] = {
  {"@pony_os_errno()", "a 'noalloc' method cannot contain an FFI call"},
  {"b()", "a 'noalloc' method cannot call a bare lambda"},
  {"a.go()", "a 'noalloc' method cannot call a behaviour, because calling one "
    "sends a message"},
  {"t.f()", "a 'noalloc' method cannot make a virtual call to a "
    "non-'noalloc' method"},
  {"(t + t)", "a 'noalloc' method cannot make a virtual call to a "
    "non-'noalloc' method"},
  {"match k | t => None end", "a 'noalloc' method cannot make a virtual call "
    "to a non-'noalloc' method"}};

// A program with `method`, in which CALL stands for `call`.
static std::string opaque_call_program(std::string method, const char* call)
{
  method.replace(method.find("CALL"), 4, call);

  return "use @pony_os_errno[I32]()\n"
    "actor Act\n"
    "  be go() => None\n"
    "class K\n"
    "interface T\n"
    "  fun f(): U8\n"
    "  fun add(that: T box): U8\n"
    "  fun eq(that: K box): Bool\n"
    "class C[Z: Any val]\n"
    "  let a: Act = Act\n"
    "  let b: @{(): U8} = @{(): U8 => 1}\n" + method + "\n"
    "actor Main\n"
    "  new create(env: Env) => None";
}

#define NOALLOC_M "  fun \\noalloc\\ m"
#define OPAQUE_PARAMS "(t: T box, k: K box): U8 =>\n    "

// An object literal with a noalloc method that makes the call.
#define NOALLOC_LITERAL \
  "object fun \\noalloc\\ x(t: T box, k: K box, a: Act, b: @{(): U8}) => " \
  "CALL end"

class NoAllocDeadCodeTest : public PassTest,
  public ::testing::WithParamInterface<const char*>
{};

TEST_P(NoAllocDeadCodeTest, AllowsCall)
{
  for(auto& c : opaque_calls)
  {
    std::string src = opaque_call_program(GetParam(), c.call);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}

INSTANTIATE_TEST_SUITE_P(Branches, NoAllocDeadCodeTest,
  ::testing::Values(
    NOALLOC_M OPAQUE_PARAMS "ifdef \"no\" then CALL end; 1",
    NOALLOC_M OPAQUE_PARAMS "ifdef not \"no\" then 1 else CALL; 2 end",
    NOALLOC_M OPAQUE_PARAMS
      "ifdef \"no\" then ifdef \"no2\" then None else CALL end end; 1",
    NOALLOC_M OPAQUE_PARAMS
      "ifdef \"no\" then 1 elseif \"no2\" then CALL; 2 else 3 end",
    NOALLOC_M "[A: U8 val]" OPAQUE_PARAMS
      "iftype A <: String then CALL end; 1",
    NOALLOC_M "[A: U8 val]" OPAQUE_PARAMS
      "iftype A <: U8 then 1 else CALL; 2 end",
    NOALLOC_M "[A: U8 val]" OPAQUE_PARAMS
      "iftype A <: String then 1 elseif A <: U8 then 2 else CALL; 3 end",
    NOALLOC_M "[A: Any val]" OPAQUE_PARAMS
      "iftype A <: U8 then iftype A <: String then CALL end end; 1",
    NOALLOC_M "[A: Any val]" OPAQUE_PARAMS
      "iftype A <: U8 then iftype A <: U8 then 1 else CALL; 2 end else 3 end",
    NOALLOC_M "[A: Any val, B: U8 val]" OPAQUE_PARAMS
      "iftype (A, B) <: (U8, String) then CALL end; 1",
    NOALLOC_M OPAQUE_PARAMS
      "iftype Z <: U8 then iftype Z <: String then CALL end end; 1",
    NOALLOC_M "[A: U8 val]" OPAQUE_PARAMS
      "iftype A <: String then if k is t then CALL end end; 1",
    // The condition of the inner iftype and of the elseif is undecided.
    NOALLOC_M "[A: U8 val, B: Any val]" OPAQUE_PARAMS
      "iftype A <: String then iftype B <: U8 then CALL end end; 1",
    NOALLOC_M "[A: U8 val, B: Any val]" OPAQUE_PARAMS
      "iftype A <: U8 then 1 elseif B <: U8 then CALL; 2 else 3 end",
    NOALLOC_M OPAQUE_PARAMS "repeat return 1 until CALL; true end",
    // A capture is evaluated in the method around the literal.
    NOALLOC_M OPAQUE_PARAMS
      "ifdef \"no\" then {()(y = CALL) => None } end; 1"));

// A guard narrows its type parameter in the specialization.
TEST_F(NoAllocOpaqueCallTest, NoAllocBranchThatGuardRulesOut)
{
  for(auto& c : opaque_calls)
  {
    std::string src = opaque_call_program(
      NOALLOC_M "[A: Any val](t: T box, k: K box): U8 iftype A <: U8 =>\n"
      "    iftype A <: U8 then 1 else CALL; 2 end\n"
      NOALLOC_M "[A: Any val](t: T box, k: K box): U8 => 3", c.call);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    DO(test_compile(src.c_str(), "expr"));
  }
}

class NoAllocCheckedCodeTest : public PassTest,
  public ::testing::WithParamInterface<const char*>
{};

TEST_P(NoAllocCheckedCodeTest, RejectsCall)
{
  for(auto& c : opaque_calls)
  {
    std::string src = opaque_call_program(GetParam(), c.call);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), c.error);
  }
}

INSTANTIATE_TEST_SUITE_P(Branches, NoAllocCheckedCodeTest,
  ::testing::Values(
    NOALLOC_M OPAQUE_PARAMS "ifdef not \"no\" then CALL end; 1",
    NOALLOC_M OPAQUE_PARAMS "ifdef \"no\" then 1 else CALL; 2 end",
    NOALLOC_M OPAQUE_PARAMS "if false then CALL end; 1",
    NOALLOC_M "[A: Any val]" OPAQUE_PARAMS
      "iftype A <: U8 then CALL end; 1",
    NOALLOC_M "[A: Any val]" OPAQUE_PARAMS
      "iftype A <: U8 then 1 else CALL; 2 end",
    NOALLOC_M "[A: U8 val]" OPAQUE_PARAMS
      "iftype A <: U8 then CALL end; 1",
    NOALLOC_M "[A: U8 val]" OPAQUE_PARAMS
      "iftype A <: String then 1 else CALL; 2 end",
    // A can be the whole union.
    NOALLOC_M "[A: (U8 | U16)]" OPAQUE_PARAMS
      "iftype A <: U8 then 1 elseif A <: U16 then 2 else CALL; 3 end",
    NOALLOC_M "[A: Any val, B: A]" OPAQUE_PARAMS
      "iftype B <: U8 then 1 else CALL; 2 end",
    NOALLOC_M "[A: Any val, B: Any val]" OPAQUE_PARAMS
      "iftype (A, B) <: (U8, U8) then 1 else CALL; 2 end",
    NOALLOC_M OPAQUE_PARAMS "iftype Z <: U8 then CALL end; 1",
    // The condition is indeterminate, because no type meets the constraint.
    NOALLOC_M "[A: (U8 val & String val)]" OPAQUE_PARAMS
      "iftype A <: U8 then CALL; 1 else 2 end",
    NOALLOC_M "[A: (U8 val & String val)]" OPAQUE_PARAMS
      "iftype A <: U8 then 1 else CALL; 2 end",
    NOALLOC_M OPAQUE_PARAMS "repeat CALL; return 1 until true end",
    NOALLOC_M OPAQUE_PARAMS
      "repeat if k is t then break end; return 1 until true else CALL; 2 end",
    NOALLOC_M OPAQUE_PARAMS "repeat None until CALL; true end; 1",
    NOALLOC_M OPAQUE_PARAMS
      "repeat if k is t then continue end; return 1 until CALL; true end; 1"));

// The rules for the enclosing code don't apply to the methods of a literal. If
// the literal is a primitive, its _init runs, even if the literal is in dead
// code.
INSTANTIATE_TEST_SUITE_P(Literals, NoAllocCheckedCodeTest,
  ::testing::Values(
    NOALLOC_M OPAQUE_PARAMS NOALLOC_LITERAL "; 1",
    NOALLOC_M OPAQUE_PARAMS "ifdef \"no\" then " NOALLOC_LITERAL " end; 1",
    NOALLOC_M "[A: U8 val]" OPAQUE_PARAMS
      "iftype A <: String then " NOALLOC_LITERAL " end; 1",
    NOALLOC_M "[A: U8 val]" OPAQUE_PARAMS
      "iftype A <: U8 then 1 else " NOALLOC_LITERAL "; 2 end",
    NOALLOC_M OPAQUE_PARAMS
      "repeat return 1 until " NOALLOC_LITERAL "; true end",
    NOALLOC_M "(x: Any tag = " NOALLOC_LITERAL "): U8 => 1"));

TEST_F(NoAllocOpaqueCallTest, NoAllocCallInIfdefDebug)
{
  for(auto& c : opaque_calls)
  {
    std::string src = opaque_call_program(
      NOALLOC_M OPAQUE_PARAMS "ifdef debug then CALL end; 1", c.call);
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    opt.release = true;
    DO(test_compile(src.c_str(), "expr"));

    TearDown();
    SetUp();
    opt.release = false;
    TEST_ERRORS_1(src.c_str(), c.error);
  }
}

TEST_F(NoAllocOpaqueCallTest, AllowedCallsInIftypeTakeLittleWork)
{
  // Only a call that would be an error needs the condition of the iftype.
  size_t work[2];

  for(bool noalloc : {false, true})
  {
    std::string type = "None";
    std::string calls;

    for(int i = 0; i < 20; i++)
    {
      type = "(" + type + " | C" + std::to_string(i) + ")";
      calls += "      N.n()\n";
    }

    std::string src =
      "primitive N\n"
      "  fun \\noalloc\\ n() => None\n"
      "  fun " + std::string(noalloc ? "\\noalloc\\ " : "") +
      "m[A: Any val]() =>\n"
      "    iftype A <: " + type + " then\n" + calls + "    end\n";

    for(int i = 0; i < 20; i++)
      src += "class val C" + std::to_string(i) + "\n";

    src +=
      "actor Main\n"
      "  new create(env: Env) => None";

    TearDown();
    SetUp();
    subtype_count_work(true);
    size_t before = subtype_work_count();
    test_compile(src.c_str(), "expr");
    work[noalloc] = subtype_work_count() - before;
    subtype_count_work(false);
    ASSERT_FALSE(HasFatalFailure());
  }

  ASSERT_LT(work[true], work[false] + (work[false] / 10));
}

TEST_F(NoAllocOpaqueCallTest, NoAllocMatchReportsErrorInDefaultArgumentOfEq)
{
  // The match comes first, so its check is the first to look up eq.
  const char* types[][2] =
  {
    {"C", "class val C"},
    {"T", "trait val T"},
    {"(C | D)",
      "class val D\n"
      "  fun \\noalloc\\ eq(that: (C | D)): Bool => true\n"
      "class val C"}
  };

  for(auto& t : types)
  {
    std::string type = t[0];
    std::string src =
      "primitive P\n"
      "  fun \\noalloc\\ m(x: " + type + ", y: " + type + "): U8 =>\n"
      "    match x | y => 1 else 2 end\n" +
      std::string(t[1]) + "\n"
      "  fun \\noalloc\\ eq(that: " + type + " = \"s\"): Bool => true\n"
      "actor Main\n"
      "  new create(env: Env) => None";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(),
      "default argument is not a subtype of the parameter type");
  }
}

// The field initializers are part of each constructor.
TEST_F(NoAllocOpaqueCallTest, NoAllocConstructorWithBranchInField)
{
  for(bool runs : {false, true})
  {
    SCOPED_TRACE(runs);
    TearDown();
    SetUp();
    std::string src = std::string(
      "use @pony_os_errno[I32]()\n"
      "class C[A: U8 val]\n"
      "  let x: I32 = iftype A <: ") + (runs ? "U8" : "String") +
      " then @pony_os_errno() else 0 end\n"
      "  new \\noalloc\\ create() => None\n"
      "actor Main\n"
      "  new create(env: Env) => None";

    if(runs)
    {
      TEST_ERRORS_1(src.c_str(),
        "a 'noalloc' method cannot contain an FFI call");
    } else {
      DO(test_compile(src.c_str(), "expr"));
    }
  }
}

// A default argument runs as part of a call that leaves out the argument.
TEST_F(NoAllocOpaqueCallTest, NoAllocWithOpaqueCallInDefaultArgument)
{
  const char* src =
    "use @pony_os_errno[I32]()\n"
    "interface T\n"
    "  fun f(): U8\n"
    "primitive Make is T\n"
    "  fun f(): U8 => 1\n"
    "  fun apply(): T box => Make\n"
    "class C\n"
    "  fun \\noalloc\\ ffi(x: I32 = @pony_os_errno()): I32 => x\n"
    "  fun \\noalloc\\ virtual(x: U8 = Make().f()): U8 => x\n"
    "actor Act\n"
    "  be \\noalloc\\ ffi(x: I32 = @pony_os_errno()) => None\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

// --- Conformance tests ---

class NoAllocConformanceTest : public PassTest
{};

TEST_F(NoAllocConformanceTest, NoAllocOnInterfaceMethodError)
{
  const char* src =
    "interface Computable\n"
    "  fun \\noalloc\\ compute(): U32\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "a 'noalloc' annotation cannot appear on an interface method",
    NULL
  };

  DO(test_expected_errors(src, "syntax", errs));
}

// An interface can't inherit a \noalloc\ method from a trait it provides.
// See ponylang/ponyc#7328.
TEST_F(NoAllocConformanceTest, InterfaceProvidingNoAllocTraitError)
{
  const char* src =
    "trait T\n"
    "  fun \\noalloc\\ f(): U64\n"
    "\n"
    "interface I is T\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "interface I inherits the 'noalloc' method f, but interfaces can't have "
    "'noalloc' methods",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(NoAllocConformanceTest, InterfaceProvidingNoAllocTraitWithBodyError)
{
  const char* src =
    "trait T\n"
    "  fun \\noalloc\\ f(): U64 => 42\n"
    "\n"
    "interface I is T\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "interface I inherits the 'noalloc' method f, but interfaces can't have "
    "'noalloc' methods",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(NoAllocConformanceTest, InterfaceProvidingNoAllocConstructorError)
{
  const char* src =
    "trait T\n"
    "  new \\noalloc\\ create()\n"
    "\n"
    "interface I is T\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "interface I inherits the 'noalloc' method create, but interfaces can't "
    "have 'noalloc' methods",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(NoAllocConformanceTest, InterfaceProvidingNoAllocSpecializationError)
{
  // Only the specialization is \noalloc\, and it is reported once.
  const char* src =
    "trait val T\n"
    "  fun \\noalloc\\ f[A: Any val](x: A): USize iftype A <: U8\n"
    "  fun f[A: Any val](x: A): USize\n"
    "\n"
    "interface val I is T\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "interface I inherits the 'noalloc' method f, but interfaces can't have "
    "'noalloc' methods",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(NoAllocConformanceTest, InterfaceProvidingNoAllocMethodGroupReportsOnce)
{
  const char* src =
    "trait val T\n"
    "  fun \\noalloc\\ f[A: Any val](x: A): USize iftype A <: U8\n"
    "  fun \\noalloc\\ f[A: Any val](x: A): USize\n"
    "\n"
    "interface val I is T\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "interface I inherits the 'noalloc' method f, but interfaces can't have "
    "'noalloc' methods",
    NULL
  };

  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(NoAllocConformanceTest, InterfaceProvidingTraitWithoutNoAlloc)
{
  const char* src =
    "trait T\n"
    "  fun f(): U64\n"
    "\n"
    "interface I is T\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "verify"));
}

TEST_F(NoAllocConformanceTest, NonNoAllocImplOfNoAllocTraitError)
{
  const char* src =
    "trait Computable\n"
    "  fun \\noalloc\\ compute(): U32\n"
    "\n"
    "class Calculator is Computable\n"
    "  fun compute(): U32 => 42\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "type does not implement its provides list",
    NULL
  };

  const char* frame0[] = {
    "a method that implements a 'noalloc' method must also be 'noalloc'",
    "is not a subtype of",
    NULL
  };

  const char** frames[] = {frame0, NULL};

  DO(test_expected_error_frames(src, "expr", errs, frames));
}

TEST_F(NoAllocConformanceTest, NoAllocImplOfNoAllocTrait)
{
  const char* src =
    "trait Computable\n"
    "  fun \\noalloc\\ compute(): U32\n"
    "\n"
    "class Calculator is Computable\n"
    "  fun \\noalloc\\ compute(): U32 => 42\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

TEST_F(NoAllocConformanceTest, NoAllocImplOfNonNoAllocInterface)
{
  const char* src =
    "interface Computable\n"
    "  fun compute(): U32\n"
    "\n"
    "class Calculator is Computable\n"
    "  fun \\noalloc\\ compute(): U32 => 42\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

// Calling a behaviour sends a message, even when the behaviour is 'noalloc'.
// See ponylang/ponyc#7350.

class NoAllocBehaviourCallTest : public PassTest
{};

TEST_F(NoAllocBehaviourCallTest, NoAllocCallsBehaviourError)
{
  const char* src =
    "actor A\n"
    "  be \\noalloc\\ notify() => None\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ call_be(a: A) => a.notify()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot call a behaviour, because calling one sends a "
    "message");
}

TEST_F(NoAllocBehaviourCallTest, NoAllocCallsBehaviourThroughTraitError)
{
  const char* src =
    "trait tag T\n"
    "  be \\noalloc\\ notify()\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ call_be(t: T) => t.notify()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot call a behaviour, because calling one sends a "
    "message");
}

TEST_F(NoAllocBehaviourCallTest, NoAllocChainsBehaviourError)
{
  const char* src =
    "actor A\n"
    "  be \\noalloc\\ notify() => None\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ call_be(a: A): A => a.>notify()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot call a behaviour, because calling one sends a "
    "message");
}

TEST_F(NoAllocBehaviourCallTest, NonNoAllocCallsBehaviour)
{
  const char* src =
    "actor A\n"
    "  be \\noalloc\\ notify() => None\n"
    "\n"
    "primitive Caller\n"
    "  fun call_be(a: A) => a.notify()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

TEST_F(NoAllocBehaviourCallTest, NoAllocBehaviourImplementingNoAllocFun)
{
  const char* src =
    "trait tag T\n"
    "  fun \\noalloc\\ tag notify()\n"
    "\n"
    "actor A is T\n"
    "  be \\noalloc\\ notify() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

TEST_F(NoAllocBehaviourCallTest, NoAllocBehaviourImplementingFunTag)
{
  const char* src =
    "trait tag T\n"
    "  fun tag notify()\n"
    "\n"
    "actor A is T\n"
    "  be \\noalloc\\ notify() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

TEST_F(NoAllocBehaviourCallTest, NoAllocBehaviourCallsBehaviourError)
{
  const char* src =
    "actor A\n"
    "  be \\noalloc\\ notify() => None\n"
    "\n"
    "actor B\n"
    "  be \\noalloc\\ ping(a: A) => a.notify()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot call a behaviour, because calling one sends a "
    "message");
}

TEST_F(NoAllocBehaviourCallTest, NoAllocCallsUnionOfNoAllocFunAndBehaviourError)
{
  const char* src =
    "trait tag T\n"
    "  fun \\noalloc\\ tag notify()\n"
    "\n"
    "actor A\n"
    "  be \\noalloc\\ notify() => None\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ f(u: (T | A)) => u.notify()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot call a behaviour, because calling one sends a "
    "message");
}

TEST_F(NoAllocBehaviourCallTest, NoAllocCallsUnionOfBehaviourAndNoAllocFunError)
{
  const char* src =
    "trait tag T\n"
    "  fun \\noalloc\\ tag notify()\n"
    "\n"
    "actor A\n"
    "  be \\noalloc\\ notify() => None\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ f(u: (A | T)) => u.notify()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot call a behaviour, because calling one sends a "
    "message");
}

TEST_F(NoAllocBehaviourCallTest, BehaviourImplementingFunTag)
{
  // Without 'noalloc', a behaviour can still implement a fun tag.
  const char* src =
    "trait tag T\n"
    "  fun tag notify()\n"
    "\n"
    "actor A is T\n"
    "  be notify() => None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

// --- Virtual call restriction tests ---

class NoAllocVirtualCallTest : public PassTest
{};

TEST_F(NoAllocVirtualCallTest, NoAllocCallsNonNoAllocInterfaceError)
{
  const char* src =
    "interface Runnable\n"
    "  fun run(): U32\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ go(r: Runnable): U32 =>\n"
    "    r.run()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method");
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallsNoAllocTrait)
{
  const char* src =
    "trait Runnable\n"
    "  fun \\noalloc\\ run(): U32\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ go(r: Runnable): U32 =>\n"
    "    r.run()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

TEST_F(NoAllocVirtualCallTest, NonNoAllocCallsNonNoAllocInterface)
{
  const char* src =
    "interface Runnable\n"
    "  fun run(): U32\n"
    "\n"
    "class C\n"
    "  fun go(r: Runnable): U32 =>\n"
    "    r.run()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

TEST_F(NoAllocVirtualCallTest, NoAllocChainCallsNonNoAllocInterfaceError)
{
  const char* src =
    "interface Settable\n"
    "  fun ref apply(v: U32): None\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ go(s: Settable) =>\n"
    "    s.>apply(1).>apply(2)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method");
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallsNonNoAllocBeInterfaceError)
{
  const char* src =
    "interface Notifiable\n"
    "  be notify(v: U32)\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ go(n: Notifiable) =>\n"
    "    n.notify(1)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  // Calling a behaviour sends a message, so it can't be made 'noalloc'.
  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot call a behaviour, because calling one sends a "
    "message");
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallsNonNoAllocGenericInterfaceError)
{
  const char* src =
    "interface Runnable\n"
    "  fun run[A](): U32\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ go(r: Runnable): U32 =>\n"
    "    r.run[U8]()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method");
}

TEST_F(NoAllocVirtualCallTest, NoAllocChainsNonNoAllocGenericInterfaceError)
{
  const char* src =
    "interface Runnable\n"
    "  fun run[A](): U32\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ go(r: Runnable) =>\n"
    "    r.>run[U8]()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method");
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallOnUnionUsesOneCapabilityOfThis)
{
  // Whether the method of A accepts HoldV depends on the capability of `this`,
  // which is the same for all members of the union. The method of B accepts it,
  // but isn't `\noalloc\`.
  auto call = [](const char* type)
  {
    return std::string(
      "class C\n"
      "interface Hold[T]\n"
      "  fun hold(x: T)\n"
      "class HoldV\n"
      "  fun hold(x: C val) => None\n"
      "trait A\n"
      "  fun \\noalloc\\ box f[T: Hold[this->C ref] ref](): U32\n"
      "trait B\n"
      "  fun box f[T: Any #any](): U32\n"
      "class D\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box f[T: Any #any](): U32 => 1\n"
      "primitive P\n"
      "  fun \\noalloc\\ run(x: ") + type + "): U32 =>\n"
      "    x.f[HoldV ref]()\n"
      "actor Main\n"
      "  new create(env: Env) => None";
  };

  TEST_COMPILE(call("((B val & A val) | D val)").c_str());
  TEST_ERRORS_1(call("((B val & A val) | D ref)").c_str(),
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method");
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallOnUnionThatFitsOnlyWithBoxThis)
{
  auto call = [](const char* typeparams, const char* type)
  {
    return std::string(
      "class val Holder[A]\n"
      "  new val create() => None\n"
      "trait HasM\n"
      "  fun \\noalloc\\ m[A: Holder[this->String ref] val](a: A): U32\n"
      "class C1 is HasM\n"
      "  fun \\noalloc\\ m[A: Holder[this->String ref] val](a: A): U32 => 1\n"
      "class C2\n"
      "  fun \\noalloc\\ m[A: Holder[this->String ref] val](a: A): U32 => 2\n"
      "type U is (C1 val | C2 ref)\n"
      "primitive P\n"
      "  fun \\noalloc\\ run") + typeparams + "(x: " + type +
      ", h: Holder[String box])\n"
      "    : U32\n"
      "  =>\n"
      "    x.m[Holder[String box]](h)\n"
      "actor Main\n"
      "  new create(env: Env) => None";
  };

  TEST_COMPILE(call("", "(C1 val | C2 ref)").c_str());
  TEST_COMPILE(call("", "U").c_str());
  TEST_COMPILE(call("[X: HasM val]", "(X | C2 ref)").c_str());
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallsNonNoAllocInferredGenericError)
{
  const char* src =
    "interface Runnable\n"
    "  fun run[A](x: A): U32\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ go(r: Runnable): U32 =>\n"
    "    r.run(U8(1))\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method");
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallsNoAllocGenericTrait)
{
  const char* src =
    "trait Runnable\n"
    "  fun \\noalloc\\ run[A](): U32\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ go(r: Runnable): U32 =>\n"
    "    r.run[U8]()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "expr"));
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallsNonNoAllocGenericBeInterfaceError)
{
  const char* src =
    "interface Notifiable\n"
    "  be notify[A]()\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ go(n: Notifiable) =>\n"
    "    n.notify[U8]()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  // Calling a behaviour sends a message, so it can't be made 'noalloc'.
  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot call a behaviour, because calling one sends a "
    "message");
}

TEST_F(NoAllocVirtualCallTest, NoAllocChainsNonNoAllocGenericBeInterfaceError)
{
  const char* src =
    "interface Notifiable\n"
    "  be notify[A]()\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ go(n: Notifiable) =>\n"
    "    n.>notify[U8]()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  // Calling a behaviour sends a message, so it can't be made 'noalloc'.
  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot call a behaviour, because calling one sends a "
    "message");
}

// iftype specializations. See ponylang/ponyc#7388.

TEST_F(NoAllocConformanceTest, NonNoAllocSpecializationOfNoAllocDefaultError)
{
  const char* src =
    "trait val Worker\n"
    "  fun \\noalloc\\ work[T: Any val](x: T): USize\n"
    "\n"
    "primitive Impl is Worker\n"
    "  fun work[T: Any val](x: T): USize iftype T <: U8 =>\n"
    "    1\n"
    "  fun \\noalloc\\ work[T: Any val](x: T): USize =>\n"
    "    0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "specialization is not 'noalloc' but the default is", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(NoAllocConformanceTest, NonNoAllocSpecializationOnTraitError)
{
  const char* src =
    "trait val Worker\n"
    "  fun work[T: Any val](x: T): USize iftype T <: U8\n"
    "  fun \\noalloc\\ work[T: Any val](x: T): USize\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  const char* errs[] = {
    "specialization is not 'noalloc' but the default is", NULL};
  DO(test_expected_errors(src, "verify", errs));
}

TEST_F(NoAllocConformanceTest, NoAllocSpecializationOfNonNoAllocDefault)
{
  const char* src =
    "trait val Worker\n"
    "  fun \\noalloc\\ work[T: Any val](x: T): USize iftype T <: U8\n"
    "  fun work[T: Any val](x: T): USize\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "verify"));
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallsUndecidedNonNoAllocSpecializationError)
{
  // The default is noalloc, but X may be U8, so the call can run the
  // specialization.
  const char* src =
    "trait val Worker\n"
    "  fun work[T: Any val](x: T): USize iftype T <: U8\n"
    "  fun \\noalloc\\ work[T: Any val](x: T): USize\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ run[X: Any val](w: Worker, x: X): USize =>\n"
    "    w.work[X](x)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method");
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallsDefaultForOwnTypeParameterError)
{
  // `w` is a Worker of the caller's T, so A is that T. It can be a String, so
  // the guard can be false and the default can run.
  const char* src =
    "trait val Worker[A: Any val]\n"
    "  fun work[T: Any val](w: Worker[T], v: Worker[U16]): USize\n"
    "  fun \\noalloc\\ work[T: Any val](w: Worker[T], v: Worker[U16]): USize\n"
    "    iftype A <: U16\n"
    "  =>\n"
    "    w.work[U16](v, v)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method");
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallsSelectedNonNoAllocSpecializationError)
{
  // The default is noalloc, but work[U8] runs the specialization.
  const char* src =
    "trait val Worker\n"
    "  fun work[T: Any val](x: T): USize iftype T <: U8\n"
    "  fun \\noalloc\\ work[T: Any val](x: T): USize\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ run(w: Worker): USize =>\n"
    "    w.work[U8](1)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method");
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallsSelectedNoAllocSpecialization)
{
  // work[U8] skips the U16 specialization, whose guard is false, and runs
  // the U8 one. Neither the U16 specialization nor the default can run.
  const char* src =
    "trait val Worker\n"
    "  fun work[T: Any val](x: T): USize iftype T <: U16\n"
    "  fun \\noalloc\\ work[T: Any val](x: T): USize iftype T <: U8\n"
    "  fun work[T: Any val](x: T): USize\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ run(w: Worker): USize =>\n"
    "    w.work[U8](1)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "verify"));
}

// Receivers for a call of `f` in a 'noalloc' method, with a behaviour and a
// function in an intersection. A concrete type's own method decides whether the
// call sends a message. Without a concrete type, a 'noalloc' function in one of
// the traits is enough.
static std::string isect_with_behaviour(const char* constraint,
  const char* body)
{
  return std::string(
    "interface tag Fn\n"
    "  fun tag f()\n"
    "interface tag Beh\n"
    "  be f()\n"
    "trait tag NoAllocF\n"
    "  fun \\noalloc\\ tag f()\n"
    "trait tag NoAllocBeh\n"
    "  be \\noalloc\\ f()\n"
    "trait tag Narrow\n"
    "  be \\noalloc\\ g[Z: Stringable val]()\n"
    "trait tag Wide\n"
    "  fun \\noalloc\\ tag g[Z: Any val]()\n"
    "interface val Stringable\n"
    "  fun string(): String iso^\n"
    "primitive NS\n"
    "actor Act\n"
    "  be \\noalloc\\ f() => None\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ call[X: ") + constraint + "](x: X) => " + body + "\n"
    "actor Main\n"
    "  new create(env: Env) => None";
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallsIsectWithMoreSpecificBehaviourError)
{
  const char* error =
    "a 'noalloc' method cannot call a behaviour, because calling one sends a "
    "message";

  for(const char* constraint : {"(Fn & Act)", "(Act & Fn)"})
  {
    for(const char* body : {"x.f()", "x.>f()"})
    {
      SCOPED_TRACE(std::string(constraint) + " " + body);
      TearDown();
      SetUp();

      std::string src = isect_with_behaviour(constraint, body);
      TEST_ERRORS_1(src.c_str(), error);
    }
  }

  TearDown();
  SetUp();

  std::string narrowed = isect_with_behaviour("Fn",
    "iftype X <: Act then x.f() end");
  TEST_ERRORS_1(narrowed.c_str(), error);

  // Fn doesn't say that its method is 'noalloc'; intersection order is
  // canonicalized so both orders report the same diagnostic.
  for(const char* constraint : {"(Fn & NoAllocBeh)", "(NoAllocBeh & Fn)"})
  {
    for(const char* body : {"x.f()", "x.>f()"})
    {
      SCOPED_TRACE(std::string(constraint) + " " + body);
      TearDown();
      SetUp();

      std::string traits = isect_with_behaviour(constraint, body);
      TEST_ERRORS_1(traits.c_str(),
        "a 'noalloc' method cannot make a virtual call to a non-'noalloc' "
        "method");
    }
  }
}

// A constraint that names an actor with a behaviour. `actor` and `other` are
// what Act and Safe list after `is`. Main passes `value` as an A, with the type
// arguments `typeargs`.
struct TypesTogether
{
  const char* typeparams;
  const char* actor;
  const char* actor_members;
  const char* other;
  const char* other_members;
  const char* typeargs;
};

static std::string call_with_types_together(const TypesTogether& c,
  const char* value)
{
  return std::string(
    "class Thing\n"
    "trait tag Named\n"
    "  fun \\noalloc\\ tag name()\n"
    "trait tag Quick[T: Any #any] is Named\n"
    "trait tag Other[T: Any #any]\n"
    "interface tag Takes[T: Any #any]\n"
    "  fun tag take(x: T)\n"
    "interface tag Gives[T: Any #any]\n"
    "  fun tag give(): T\n"
    "interface val Phantom[T: Any #any]\n"
    "class val Box[T: Any #any]\n"
    "actor Act is ") + c.actor + "\n"
    "  be \\noalloc\\ name() => None\n" + c.actor_members +
    "class Safe is " + c.other + "\n"
    "  new tag create() => None\n"
    "  fun \\noalloc\\ tag name() => None\n" + c.other_members +
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run[" + c.typeargs + "](" + value + ")\n"
    "  fun \\noalloc\\ run[" + c.typeparams + " & (Act tag | Safe tag))](\n"
    "    a: A) =>\n"
    "    a.name()\n";
}

TEST_F(NoAllocVirtualCallTest, ConstraintsThatAnActorCannotSatisfyTogether)
{
  const TypesTogether cases[] = {
    // A can only be a Safe.
    {"A: (Quick[A]", "Quick[Safe tag]", "", "Quick[Safe tag]", "", "Safe tag"},
    // Act's method doesn't take a String.
    {"X: String, A: (Named & Takes[X]",
      "Named", "  fun tag take(x: U8) => None\n",
      "Named", "  fun tag take(x: String) => None\n", "String, Safe tag"},
    {"X: String, A: (Named & Takes[Array[X] val]",
      "Named", "  fun tag take(x: Array[U8] val) => None\n",
      "Named", "  fun tag take(x: Array[String] val) => None\n",
      "String, Safe tag"},
    // Act's method doesn't return a String.
    {"X: String, A: (Named & Gives[X]",
      "Named", "  fun tag give(): U8 => 0\n",
      "Named", "  fun tag give(): String => \"\"\n", "String, Safe tag"},
    // For Act, X would have to be two types.
    {"X: Any val, A: (Quick[X] & Other[X]",
      "(Quick[U8] & Other[String])", "", "(Quick[U8] & Other[U8])", "",
      "U8, Safe tag"},
    {"X: Any val, A: (Quick[X] & Takes[X]",
      "Quick[U8]", "  fun tag take(x: String) => None\n",
      "Quick[U8]", "  fun tag take(x: U8) => None\n", "U8, Safe tag"},
    {"X: Any val, Y: Any val, A: (Quick[(X, Y)] & Other[(Y, X)]",
      "(Quick[(U8, U8)] & Other[(U8, String)])", "",
      "(Quick[(U8, U16)] & Other[(U16, U8)])", "", "U8, U16, Safe tag"},
    {"X: Any val, A: (Quick[Array[X] val] & Other[X]",
      "(Quick[Array[U8] val] & Other[String])", "",
      "(Quick[Array[U8] val] & Other[U8])", "", "U8, Safe tag"},
    // B->X is never a ref.
    {"B: Thing #read, X: Thing iso, A: (Quick[B->X]",
      "Quick[Thing ref]", "", "Quick[Thing val]", "",
      "Thing val, Thing iso, Safe tag"},
    // X! is always a tag.
    {"X: Thing iso, A: (Quick[X!]", "Quick[Thing iso]", "",
      "Quick[Thing tag]", "", "Thing iso, Safe tag"}};

  for(const TypesTogether& c : cases)
  {
    SCOPED_TRACE(std::string(c.typeparams) + " with " + c.actor +
      c.actor_members);
    TearDown();
    SetUp();

    std::string src = call_with_types_together(c, "Safe");
    DO(test_compile(src.c_str(), "verify"));
  }
}

TEST_F(NoAllocVirtualCallTest, ConstraintsThatAnActorSatisfiesTogetherError)
{
  // Main passes an Act, and the call sends a message.
  const TypesTogether cases[] = {
    // A is the union, so it isn't a subtype of Act.
    {"A: (Quick[A]", "Quick[(Act tag | Safe tag)]", "",
      "Quick[(Act tag | Safe tag)]", "", "(Act tag | Safe tag)"},
    {"X: String, A: (Named & Takes[X]",
      "Named", "  fun tag take(x: (U8 | String)) => None\n",
      "Named", "", "String, Act tag"},
    // The capabilities don't have to be the same.
    {"X: String, A: (Named & Takes[X]",
      "Named", "  fun tag take(x: String tag) => None\n",
      "Named", "", "String, Act tag"},
    {"X: Thing box, A: (Named & Gives[X]",
      "Named", "  fun tag give(): Thing val => recover Thing end\n",
      "Named", "", "Thing box, Act tag"},
    {"X: (U8 | String), A: (Named & Gives[X]",
      "Named", "  fun tag give(): U8 => 0\n", "Named", "", "U8, Act tag"},
    {"X: Any val, A: (Quick[X] & Other[X]",
      "(Quick[U8] & Other[U8])", "", "Named", "", "U8, Act tag"},
    // Act has two Quick traits, and one of them fits.
    {"X: Any val, A: (Quick[X] & Other[X]",
      "(Quick[U8] & Quick[String] & Other[String])", "", "Named", "",
      "String, Act tag"},
    {"X: Any val, Y: Any val, A: (Quick[(X, Array[Y] val)] & Other[(Y, X)]",
      "(Quick[(U8, Array[U16] val)] & Other[(U16, U8)])", "", "Named", "",
      "U8, U16, Act tag"},
    {"B: Thing #read, X: Thing ref, A: (Quick[B->X]", "Quick[Thing box]", "",
      "Named", "", "Thing box, Thing ref, Act tag"},
    {"X: Thing iso, A: (Quick[X!]", "Quick[Thing tag]", "", "Named", "",
      "Thing iso, Act tag"},
    // Phantom has no methods, so all Phantom types are the same type.
    {"X: U8, A: (Quick[Phantom[X]]", "Quick[Phantom[String]]", "", "Named", "",
      "U8, Act tag"},
    {"X: U8, A: (Quick[Box[Phantom[X]]]", "Quick[Box[Phantom[String]]]", "",
      "Named", "", "U8, Act tag"},
    {"X: U8, A: (Quick[(U8, Phantom[X])]", "Quick[(U8, Phantom[String])]", "",
      "Named", "", "U8, Act tag"},
    {"X: Any val, A: (Quick[Phantom[X]] & Other[X]",
      "(Quick[Phantom[String]] & Other[U8])", "", "Named", "",
      "U8, Act tag"}};

  for(const TypesTogether& c : cases)
  {
    SCOPED_TRACE(std::string(c.typeparams) + " with " + c.actor +
      c.actor_members);
    TearDown();
    SetUp();

    std::string src = call_with_types_together(c, "Act");
    TEST_ERRORS_1(src.c_str(),
      "a 'noalloc' method cannot call a behaviour, because calling one sends a "
      "message");
  }
}

TEST_F(NoAllocVirtualCallTest, ConstraintWithAGenericActor)
{
  const std::string prelude =
    "class K\n"
    "interface val Phantom[T: Any #any]\n"
    "trait tag Quick[T: Any #any]\n"
    "  fun \\noalloc\\ tag name()\n"
    "class Safe[T: Any #any] is Quick[T]\n"
    "  new tag create() => None\n"
    "  fun \\noalloc\\ tag name() => None\n"
    "actor Act[T: Any #any] is Quick[T]\n"
    "  new create() => None\n"
    "  be \\noalloc\\ name() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n";
  const std::string call = "](a: A) =>\n    a.name()\n";

  // X! is always a tag.
  std::string valid = prelude +
    "    run[K iso, Safe[K tag] tag](Safe[K tag])\n"
    "  fun \\noalloc\\ run[X: K iso,\n"
    "    A: (Quick[X!] & (Act[K iso] tag | Safe[K tag] tag))" + call;
  DO(test_compile(valid.c_str(), "verify"));

  // Main passes an Act in each of these.
  for(const char* rest : {
    "    run[U8, Act[U8] tag](Act[U8])\n"
      "  fun \\noalloc\\ run[X: Any val,\n"
      "    A: (Act[X] tag & (Act[U8] tag | Safe[U8] tag))",
    "    run[U8, Act[Phantom[String]] tag](Act[Phantom[String]])\n"
      "  fun \\noalloc\\ run[X: U8, A: (Act[Phantom[X]] tag &\n"
      "    (Act[Phantom[String]] tag | Safe[U8] tag))"})
  {
    SCOPED_TRACE(rest);
    TearDown();
    SetUp();
    std::string src = prelude + rest + call;
    TEST_ERRORS_1(src.c_str(),
      "a 'noalloc' method cannot call a behaviour, because calling one sends a "
      "message");
  }
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallsIsectWithMoreSpecificFunction)
{
  for(const char* constraint : {"(Beh & NoAllocF)", "(NoAllocF & Beh)",
    "(NoAllocF & NoAllocBeh)", "(NoAllocBeh & NoAllocF)", "(NoAllocF & Act)"})
  {
    for(const char* body : {"x.f()", "x.>f()"})
    {
      SCOPED_TRACE(std::string(constraint) + " " + body);
      TearDown();
      SetUp();

      std::string src = isect_with_behaviour(constraint, body);
      DO(test_compile(src.c_str(), "verify"));
    }
  }

  // Narrow's behaviour can't take NS.
  for(const char* constraint : {"(Narrow & Wide)", "(Wide & Narrow)"})
  {
    for(const char* body : {"x.g[U8]()", "x.g[NS]()"})
    {
      SCOPED_TRACE(std::string(constraint) + " " + body);
      TearDown();
      SetUp();

      std::string src = isect_with_behaviour(constraint, body);
      DO(test_compile(src.c_str(), "verify"));
    }
  }
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallsIsectWithArgsOnlyBehaviourTakesError)
{
  // The noalloc function doesn't accept the type argument, and the behaviour
  // does. Intersection order is canonicalized so both orders report the same
  // diagnostic.
  for(const char* constraint : {"(WideBeh & NarrowF)", "(NarrowF & WideBeh)"})
  {
    SCOPED_TRACE(constraint);
    TearDown();
    SetUp();

    std::string src = isect_with_behaviour(constraint, "x.g[NS]()") +
      "\ntrait tag NarrowF\n"
      "  fun \\noalloc\\ tag g[Z: Stringable val]()\n"
      "trait tag WideBeh\n"
      "  be \\noalloc\\ g[Z: Any val]()";
    TEST_ERRORS_1(src.c_str(),
      "a 'noalloc' method cannot make a virtual call to a non-'noalloc' "
      "method");
  }
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallsUnionWithNonNoAllocMemberError)
{
  // A's U8 specialization is noalloc, but a B receiver runs B's method.
  const char* src =
    "trait val A\n"
    "  fun \\noalloc\\ work[T: Any val](x: T): USize iftype T <: U8\n"
    "  fun work[T: Any val](x: T): USize\n"
    "\n"
    "trait val B\n"
    "  fun work[T: Any val](x: T): USize\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ f(u: (A | B)): USize => u.work[U8](1)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method");
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallsUnionConstraintWithNonNoAllocMemberError)
{
  const char* src =
    "trait val A\n"
    "  fun \\noalloc\\ work[T: Any val](x: T): USize iftype T <: U8\n"
    "  fun work[T: Any val](x: T): USize\n"
    "\n"
    "trait val B\n"
    "  fun work[T: Any val](x: T): USize\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ f[W: (A | B)](w: W): USize => w.work[U8](1)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method");
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallsUnionAliasWithNonNoAllocMemberError)
{
  const char* src =
    "trait val A\n"
    "  fun \\noalloc\\ work[T: Any val](x: T): USize iftype T <: U8\n"
    "  fun work[T: Any val](x: T): USize\n"
    "\n"
    "trait val B\n"
    "  fun work[T: Any val](x: T): USize\n"
    "\n"
    "type AB is (A | B)\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ f(u: AB): USize => u.work[U8](1)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method");
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallsIsectConstraintWithUnionWithNonNoAllocMemberError)
{
  // A type that satisfies the constraint can be an A, whose U8 specialization
  // isn't noalloc.
  const char* src =
    "trait val Marker\n"
    "\n"
    "trait val B\n"
    "  fun \\noalloc\\ m[T: Any val](): USize iftype T <: U8\n"
    "  fun m[T: Any val](): USize\n"
    "\n"
    "trait val A\n"
    "  fun m[T: Any val](): USize iftype T <: U8\n"
    "  fun m[T: Any val](): USize\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ run[X: (Marker & (B | A))](x: X): USize => x.m[U8]()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method");
}

TEST_F(NoAllocVirtualCallTest,
  NoAllocCallsIsectConstraintWithUnionWithoutCommonSignatureError)
{
  // The union inside the constraint has no method that `lookup` finds, because
  // A's doesn't agree with C's. The call uses B's.
  const char* src =
    "trait val Marker\n"
    "\n"
    "trait val A\n"
    "  fun m(x: (U8 | None)): (U8 | None)\n"
    "\n"
    "trait val B\n"
    "  fun m(x: U8): U8\n"
    "\n"
    "trait val C\n"
    "  fun m(x: U8): U8\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ run[X: (((A & B) | C) & Marker)](x: X): U8 => x.m(1)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method");
}

TEST_F(NoAllocVirtualCallTest,
  NoAllocCallsIsectConstraintWithUnionWithMemberWithoutMethodError)
{
  // B has no method m, so an object that is a B and a C has only C's, which
  // isn't noalloc.
  const char* src =
    "trait val A\n"
    "  fun \\noalloc\\ m(): U8\n"
    "\n"
    "trait val B\n"
    "  fun other(): U8\n"
    "\n"
    "trait val C\n"
    "  fun m(): U8\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ run[X: ((A | B) & C)](x: X): U8 => x.m()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method");
}

TEST_F(NoAllocVirtualCallTest,
  NoAllocCallsIsectWithNoAllocMethodForOtherTypeArgsError)
{
  // A's method is noalloc, but it can't take the type argument. So an object
  // can run a specialization or a default method that isn't noalloc.
  const char* src =
    "primitive P\n"
    "\n"
    "trait A\n"
    "  fun \\noalloc\\ box f[T: P](): U32\n"
    "  fun box one(): U32\n"
    "\n"
    "trait B\n"
    "  fun box f[T: Any val](): (U32 | None)\n"
    "  fun box two(): U32\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ run(x: (A box & B box)): None =>\n"
    "    x.f[U8]()\n"
    "    None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method");
}

TEST_F(NoAllocVirtualCallTest,
  NoAllocCallsIsectWithNoAllocMethodForOtherTypeArgsLastError)
{
  // A's method is noalloc, but it can't take the type argument. So an object
  // can run a specialization or a default method that isn't noalloc.
  const char* src =
    "primitive P\n"
    "\n"
    "trait A\n"
    "  fun \\noalloc\\ box f[T: P](): U32\n"
    "  fun box one(): U32\n"
    "\n"
    "trait B\n"
    "  fun box f[T: Any val](): (U32 | None)\n"
    "  fun box two(): U32\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ run(x: (B box & A box)): None =>\n"
    "    x.f[U8]()\n"
    "    None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method");
}

TEST_F(NoAllocVirtualCallTest,
  NoAllocCallsIsectWithNoAllocMethodWithThisForOtherTypeArgsError)
{
  // As above, with `this` in the constraint.
  const char* src =
    "class C\n"
    "\n"
    "interface Hold[T]\n"
    "  fun hold(x: T)\n"
    "\n"
    "class HoldC\n"
    "  fun hold(x: C box) => None\n"
    "\n"
    "trait A\n"
    "  fun \\noalloc\\ box f[T: Hold[this->C ref]](): U32\n"
    "  fun box one(): U32\n"
    "\n"
    "trait B\n"
    "  fun box f[T: Any #any](): (U32 | None)\n"
    "  fun box two(): U32\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ run(x: (B box & A box)): None =>\n"
    "    x.f[U8]()\n"
    "    None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_ERRORS_1(src,
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method");
}

TEST_F(NoAllocVirtualCallTest,
  NoAllocCallsIsectWithNoAllocMethodWithThisForTypeArgs)
{
  // `this` is a box here, and HoldC can hold a C box.
  const char* src =
    "class C\n"
    "\n"
    "interface Hold[T]\n"
    "  fun hold(x: T)\n"
    "\n"
    "class HoldC\n"
    "  fun hold(x: C box) => None\n"
    "\n"
    "trait A\n"
    "  fun \\noalloc\\ box f[T: Hold[this->C ref] ref](): U32\n"
    "  fun box one(): U32\n"
    "\n"
    "trait B\n"
    "  fun box f[T: Any #any](): (U32 | None)\n"
    "  fun box two(): U32\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ run(x: (B box & A box)): None =>\n"
    "    x.f[HoldC ref]()\n"
    "    None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}

TEST_F(NoAllocVirtualCallTest,
  NoAllocCallsIsectConstraintWithNoAllocMethodWithThis)
{
  // `this` stands for X, and X->C can be a C ref or a C box.
  const char* src =
    "class C\n"
    "\n"
    "interface Hold[T]\n"
    "  fun hold(x: T)\n"
    "\n"
    "class HoldC\n"
    "  fun hold(x: C box) => None\n"
    "\n"
    "trait A\n"
    "  new tag create()\n"
    "  fun \\noalloc\\ box f[T: Hold[this->C ref] ref](): U32\n"
    "  fun box one(): U32\n"
    "\n"
    "trait B\n"
    "  fun box f[T: Any #any](): (U32 | None)\n"
    "  fun box two(): U32\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ run[X: (B #read & A #read)](x: X): None =>\n"
    "    x.f[Hold[X->C ref] ref]()\n"
    "    None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);
}

TEST_F(NoAllocVirtualCallTest,
  NoAllocCallsIsectWithNoAllocMethodThatNeedsConcrete)
{
  // A's method requires a concrete type argument, so a non-concrete type
  // argument (`Make val`) cannot use A to guarantee that the call is 'noalloc'.
  const char* src =
    "interface val Make\n"
    "  new val create()\n"
    "\n"
    "trait A\n"
    "  fun \\noalloc\\ box f[T: Make val](): U32\n"
    "  fun box one(): U32\n"
    "\n"
    "trait B\n"
    "  fun box f[T: Any val](): (U32 | None)\n"
    "  fun box two(): U32\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ run(x: (A box & B box)): None =>\n"
    "    x.f[Make val]()\n"
    "    None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_expected_error_with_frame(src, "expr",
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method",
    "this method doesn't accept the type arguments of the call"));

  // With a concrete type argument that satisfies Make, A's 'noalloc' method
  // applies and the call is accepted.
  TearDown();
  SetUp();

  const char* ok_src =
    "interface val Make\n"
    "  new val create()\n"
    "\n"
    "primitive ConcreteMake is Make\n"
    "  new create() => None\n"
    "\n"
    "trait A\n"
    "  fun \\noalloc\\ box f[T: Make val](): U32\n"
    "  fun box one(): U32\n"
    "\n"
    "trait B\n"
    "  fun box f[T: Any val](): (U32 | None)\n"
    "  fun box two(): U32\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ run(x: (A box & B box)): None =>\n"
    "    x.f[ConcreteMake]()\n"
    "    None\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(ok_src);
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallIndeterminateGuardPropagation)
{
  const char* primary =
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method";
  const char* indet_frame =
    "could not determine which specialization of this method runs";
  const char* not_noalloc_frame =
    "this method is not marked 'noalloc'";

  const std::string header =
    "primitive P1\n"
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "trait tag OtherI\n"
    "trait tag IndetNoAlloc\n"
    "  fun \\noalloc\\ tag m[T: Any val]() iftype T <: LoopI val\n"
    "  fun \\noalloc\\ tag m[T: Any val]()\n"
    "trait tag GoodNoAlloc\n"
    "  fun \\noalloc\\ tag m[T: Any val]()\n"
    "trait tag BadNoAlloc\n"
    "  fun tag m[T: Any val]()\n"
    "trait tag FailBeforeIndet\n"
    "  fun tag m[T: Any val, U: Any val]() iftype U <: OtherI val\n"
    "  fun \\noalloc\\ tag m[T: Any val, U: Any val]() iftype T <: LoopI val\n"
    "  fun tag m[T: Any val, U: Any val]()\n"
    "trait tag CompoundGuards\n"
    "  fun \\noalloc\\ tag and_false[T: Any val]()\n"
    "    iftype T <: LoopI val and T <: P1 val\n"
    "  fun \\noalloc\\ tag and_false[T: Any val]()\n"
    "  fun \\noalloc\\ tag or_true[T: Any val]()\n"
    "    iftype T <: LoopI val or T <: Any val\n"
    "  fun \\noalloc\\ tag or_true[T: Any val]()\n"
    "  fun \\noalloc\\ tag and_undecided[T: Any val, U: Any val]()\n"
    "    iftype T <: LoopI val and U <: OtherI val\n"
    "  fun \\noalloc\\ tag and_undecided[T: Any val, U: Any val]()\n";

  // 1) A checked member whose specialization guard finishes as indeterminate
  // cannot pass even when every declaration in the method group is 'noalloc'.
  {
    std::string src = header +
      "primitive Caller\n"
      "  fun \\noalloc\\ run(x: IndetNoAlloc) =>\n"
      "    x.m[GrowBare[P1] val]()\n"
      "actor Main\n"
      "  new create(env: Env) => None";
    DO(test_expected_error_with_frame(src.c_str(), "expr", primary,
      indet_frame));
  }

  // 2) A passing sibling member in an intersection lets the enclosing
  // 'noalloc' check finish as pass in either `&` order.
  for(const char* recv : {"(IndetNoAlloc & GoodNoAlloc)",
    "(GoodNoAlloc & IndetNoAlloc)"})
  {
    SCOPED_TRACE(recv);
    TearDown();
    SetUp();
    std::string src = header +
      "primitive Caller\n"
      "  fun \\noalloc\\ run(x: " + recv + ") =>\n"
      "    x.m[GrowBare[P1] val]()\n"
      "actor Main\n"
      "  new create(env: Env) => None";
    TEST_COMPILE(src.c_str());
  }

  // 3) A reachable non-'noalloc' specialization preceding the indeterminate
  // guard reports the concrete failure (not indeterminate).
  {
    TearDown();
    SetUp();
    std::string src = header +
      "primitive Caller\n"
      "  fun \\noalloc\\ run[U: Any val](x: FailBeforeIndet) =>\n"
      "    x.m[GrowBare[P1] val, U]()\n"
      "actor Main\n"
      "  new create(env: Env) => None";
    DO(test_expected_error_with_frame(src.c_str(), "expr", primary,
      not_noalloc_frame));
  }

  // 4) Union 3-valued precedence: INDETERMINATE with OK reports indeterminate,
  // while FAIL dominates INDETERMINATE in either union order.
  for(const char* recv : {"(IndetNoAlloc | GoodNoAlloc)",
    "(GoodNoAlloc | IndetNoAlloc)"})
  {
    SCOPED_TRACE(recv);
    TearDown();
    SetUp();
    std::string src = header +
      "primitive Caller\n"
      "  fun \\noalloc\\ run(x: " + recv + ") =>\n"
      "    x.m[GrowBare[P1] val]()\n"
      "actor Main\n"
      "  new create(env: Env) => None";
    DO(test_expected_error_with_frame(src.c_str(), "expr", primary,
      indet_frame));
  }

  for(const char* recv : {"(IndetNoAlloc | BadNoAlloc)",
    "(BadNoAlloc | IndetNoAlloc)"})
  {
    SCOPED_TRACE(recv);
    TearDown();
    SetUp();
    std::string src = header +
      "primitive Caller\n"
      "  fun \\noalloc\\ run(x: " + recv + ") =>\n"
      "    x.m[GrowBare[P1] val]()\n"
      "actor Main\n"
      "  new create(env: Env) => None";
    DO(test_expected_error_with_frame(src.c_str(), "expr", primary,
      not_noalloc_frame));
  }

  // 5) Intersection 3-valued precedence: INDETERMINATE dominates FAIL in
  // either `&` order when no member is OK.
  for(const char* recv : {"(IndetNoAlloc & BadNoAlloc)",
    "(BadNoAlloc & IndetNoAlloc)"})
  {
    SCOPED_TRACE(recv);
    TearDown();
    SetUp();
    std::string src = header +
      "primitive Caller\n"
      "  fun \\noalloc\\ run(x: " + recv + ") =>\n"
      "    x.m[GrowBare[P1] val]()\n"
      "actor Main\n"
      "  new create(env: Env) => None";
    DO(test_expected_error_with_frame(src.c_str(), "expr", primary,
      indet_frame));
  }

  // 6) Compound `and`/`or` guards: controlling outcomes (`false` for `and`,
  // `true` for `or`) override indeterminate, while indeterminate dominates
  // undecided.
  {
    TearDown();
    SetUp();
    std::string src = header +
      "primitive Caller\n"
      "  fun \\noalloc\\ run(x: CompoundGuards) =>\n"
      "    x.and_false[GrowBare[P1] val]()\n"
      "    x.or_true[GrowBare[P1] val]()\n"
      "actor Main\n"
      "  new create(env: Env) => None";
    TEST_COMPILE(src.c_str());
  }

  {
    TearDown();
    SetUp();
    std::string src = header +
      "primitive Caller\n"
      "  fun \\noalloc\\ run[U: Any val](x: CompoundGuards) =>\n"
      "    x.and_undecided[GrowBare[P1] val, U]()\n"
      "actor Main\n"
      "  new create(env: Env) => None";
    DO(test_expected_error_with_frame(src.c_str(), "expr", primary,
      indet_frame));
  }
}

TEST_F(NoAllocVirtualCallTest, NoAllocConstructorOnConstructableReceiver)
{
  const char* primary =
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method";
  const char* ctor_frame =
    "this method is a constructor, not a 'noalloc' function";

  // 1) Constructable type parameter constrained by an interface or trait
  // (including `new \noalloc\` on a trait) fails before code generation for
  // both explicit `A.create()` and implicit desugared `A`.
  const char* rejected_cases[] =
  {
    "interface val Make\n"
    "  new val create()\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ bad[A: Make val](): A => A.create()\n"
    "actor Main\n"
    "  new create(env: Env) => None",

    "interface val Make\n"
    "  new val create()\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ bad[A: Make val](): A => A\n"
    "actor Main\n"
    "  new create(env: Env) => None",

    "trait val Make\n"
    "  new val create()\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ bad[A: Make val](): A => A.create()\n"
    "actor Main\n"
    "  new create(env: Env) => None",

    "trait val MakeNoAlloc\n"
    "  new \\noalloc\\ val create()\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ bad[A: MakeNoAlloc val](): A => A.create()\n"
    "actor Main\n"
    "  new create(env: Env) => None",

    // Constructable interface intersected with a union of two concrete types
    // does not identify a single concrete type.
    "interface val Make\n"
    "  new val create()\n"
    "class val C1 is Make\n"
    "  new val create() => None\n"
    "class val C2 is Make\n"
    "  new val create() => None\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ bad[A: (Make val & (C1 val | C2 val))](): A =>\n"
    "    A.create()\n"
    "actor Main\n"
    "  new create(env: Env) => None",

    // A `new` method group with an indeterminate `iftype` guard still settles
    // immediately as `fail` by method kind (not indeterminate).
    "primitive P1\n"
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "class GrowBare[X]\n"
    "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
    "trait val MakeSpec\n"
    "  new \\noalloc\\ val create[T: Any val]() iftype T <: LoopI val\n"
    "  new \\noalloc\\ val create[T: Any val]()\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ bad[A: MakeSpec val](): A =>\n"
    "    A.create[GrowBare[P1] val]()\n"
    "actor Main\n"
    "  new create(env: Env) => None"
  };

  for(size_t i = 0; i < sizeof(rejected_cases) / sizeof(rejected_cases[0]); i++)
  {
    SCOPED_TRACE(i);
    TearDown();
    SetUp();
    DO(test_expected_error_with_frame(rejected_cases[i], "expr", primary,
      ctor_frame));
  }

  // 2) Single concrete class/actor constructors, intersections or `iftype`
  // narrowings to a single concrete type, and unsatisfiable intersections pass
  // before code generation (deferred to release-build verification).
  const char* accepted_cases[] =
  {
    "interface val Make\n"
    "  new val create()\n"
    "class val C1 is Make\n"
    "  new val create() => None\n"
    "actor Act\n"
    "  new create() => None\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ ok_cls(): C1 => C1.create()\n"
    "  fun \\noalloc\\ ok_act(): Act => Act.create()\n"
    "  fun \\noalloc\\ ok_isect[A: (C1 val & Make val)](): A => A.create()\n"
    "  fun \\noalloc\\ ok_iftype[A: Make val](): (A | None) =>\n"
    "    iftype A <: C1 val then A.create() else None end\n"
    "actor Main\n"
    "  new create(env: Env) => None",

    "class val C1\n"
    "  new val create() => None\n"
    "class val C2\n"
    "  new val create() => None\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ ok_unsat[A: (C1 val & C2 val)](): A => A.create()\n"
    "actor Main\n"
    "  new create(env: Env) => None"
  };

  for(size_t i = 0; i < sizeof(accepted_cases) / sizeof(accepted_cases[0]); i++)
  {
    SCOPED_TRACE(i);
    TearDown();
    SetUp();
    DO(test_compile(accepted_cases[i], "expr"));
  }

  // 3) A `be` method group with an indeterminate `iftype` guard also settles
  // immediately as a behaviour error (not indeterminate) when checked through a
  // union whose other arm is a `'noalloc'` function.
  {
    TearDown();
    SetUp();
    const char* be_src =
      "primitive P1\n"
      "class W[X]\n"
      "interface LoopI\n"
      "  fun f(): LoopI\n"
      "class GrowBare[X]\n"
      "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
      "trait tag IndetBe\n"
      "  be \\noalloc\\ m[T: Any val]() iftype T <: LoopI val\n"
      "  be \\noalloc\\ m[T: Any val]()\n"
      "trait tag GoodFn\n"
      "  fun \\noalloc\\ tag m[T: Any val]()\n"
      "primitive Caller\n"
      "  fun \\noalloc\\ bad(x: (IndetBe | GoodFn)) =>\n"
      "    x.m[GrowBare[P1] val]()\n"
      "actor Main\n"
      "  new create(env: Env) => None";
    TEST_ERRORS_1(be_src,
      "a 'noalloc' method cannot call a behaviour, because calling one sends "
      "a message");
  }
}

// A program with the call `body` in a noalloc method that has the type
// parameters `typeparams` and the parameter `a: type`. `name` is noalloc in
// Safe, SafeTag, SafeTrait and SafeAct.
static std::string noalloc_call_program(const char* typeparams,
  const char* type, const char* body)
{
  return std::string(
    "class Safe\n"
    "  fun \\noalloc\\ tag name() => None\n"
    "  fun \\noalloc\\ tag arg[T: Any val]() => None\n"
    "class SafeTag is SafeTrait\n"
    "  fun \\noalloc\\ tag name() => None\n"
    "trait tag SafeTrait\n"
    "  fun \\noalloc\\ tag name()\n"
    "class Bad\n"
    "  fun tag name() => None\n"
    "  fun tag arg[T: Any val]() => None\n"
    "class Bad2\n"
    "  fun tag name() => None\n"
    "  fun tag arg[T: Any val]() => None\n"
    "class Bad3 is Named\n"
    "  fun tag name() => None\n"
    "trait tag Named\n"
    "  fun tag name()\n"
    "class NoName\n"
    "actor Act\n"
    "  be name() => None\n"
    "actor Act2\n"
    "  be name() => None\n"
    "actor SafeAct is (SafeTrait & BeNamed)\n"
    "  be \\noalloc\\ name() => None\n"
    "trait tag BeNamed\n"
    "  be name()\n"
    "class val P\n"
    "trait ArgP\n"
    "  fun \\noalloc\\ box arg[T: P](): U32\n"
    "trait ArgAny\n"
    "  fun box arg[T: Any val](): (U32 | None)\n"
    "class Generic[T: Any val]\n"
    "  fun tag name() => None\n"
    "interface tag Other\n"
    "  fun tag other()\n"
    "class HasOther[T: Any val]\n"
    "  fun tag name() => None\n"
    "  fun tag other() => None\n"
    "trait tag GenericTrait[T: Any val]\n"
    "  fun tag name()\n"
    "class GenericU16 is GenericTrait[U16]\n"
    "  fun tag name() => None\n"
    "type SafeOrBad is (Safe | Bad)\n"
    "type SafeOrBad2 is (Safe | Bad2)\n"
    "type OnlySafe is (SafeOrBad & SafeOrBad2)\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ run[") + typeparams + "](a: " + type + ") =>\n" +
    "    " + body + "\n" +
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) => None";
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallOnConstraintThatRulesOutTypes)
{
  // Each constraint has a type with a `name` or an `arg` that isn't noalloc or
  // that is a behaviour, but the object can't have that type where the call is.
  struct { const char* typeparams; const char* type; const char* body; }
    cases[] =
  {
    {"A: ((Safe | Bad) & (Safe | Bad2))", "A", "a.name()"},
    {"A: ((Bad | Safe) & (Bad2 | Safe))", "A", "a.name()"},
    {"A: ((Safe | Bad) & (Safe | Bad2))", "A", "a.>name()"},
    {"A: ((Safe | Bad) & (Safe | Bad2))", "A", "a.arg[U8]()"},
    {"A: ((Safe | Bad) & (Safe | Bad2) & (Safe | Bad3))", "A", "a.name()"},
    {"A: ((Safe | Bad) & (Safe | NoName))", "A", "a.name()"},
    {"A: ((Safe | Bad) & (Safe | Named ref))", "A", "a.name()"},
    {"A: ((Safe val | Bad ref) & (Safe val | Bad val))", "A", "a.name()"},
    {"A: (SafeOrBad & SafeOrBad2)", "A", "a.name()"},
    {"A: OnlySafe", "A", "a.name()"},
    {"B: ((Safe | Bad) & (Safe | Bad2)), A: B", "A", "a.name()"},
    {"B: (Safe | Bad), A: (B & (Safe | Bad2))", "A", "a.name()"},
    {"A: ((Safe | Bad) & (Safe | Bad2))", "A!", "a.name()"},
    {"A: ((Safe tag | SafeTag tag | Bad iso) & Any tag)", "A!", "a.name()"},
    {"B: Con #read, A: ((Safe val | SafeTag val | Bad ref) & Any val)", "B->A",
      "a.name()"},
    {"A: ((Safe | Bad) & (Safe | Bad2))", "(A | Safe)", "a.name()"},
    {"B: Con #read, A: ((Safe | Bad) & (Safe | Bad2))", "B->A", "a.name()"},
    {"A: (Safe | Bad)", "A",
      "iftype A <: (Safe | Bad2) then a.name() end"},
    // A can only be a Bad2 here, so the check of the generated code decides.
    {"A: ((Act tag | Bad2 tag) & Bad2 tag)", "A", "a.name()"},
    {"A: ((Bad2 tag | Act tag) & Bad2 tag)", "A", "a.name()"},
    {"A: (Bad2 tag & (Act tag | Bad2 tag))", "A", "a.>name()"},
    {"A: ((Bad tag | Bad2 tag) & (Bad2 tag | Bad3 tag))", "A", "a.name()"},
    {"A: ((Bad tag | Bad2 tag) & (Bad3 tag | Bad tag))", "A", "a.name()"},
    {"A: ((Act tag | Bad2 tag) & (Act2 tag | Bad2 tag))", "A", "a.>name()"},
    {"A: ((Bad val | Bad2 tag) & (Bad #share | Bad3 tag))", "A", "a.name()"},
    {"A: ((Generic[U8] tag | Bad tag) & (Generic[U8] tag | Bad2 tag))", "A",
      "a.name()"},
    {"A: ((Bad tag | Bad2 tag) & (Bad2 tag | Bad3 tag))", "A!", "a.name()"},
    {"A: (Bad tag | Bad2 tag)", "A",
      "iftype A <: (Bad2 tag | Bad3 tag) then a.name() end"},
    {"B: Bad tag, A: ((B! | Bad2 tag) & (B! | Bad3 tag))", "A", "a.name()"},
    {"A: (Bad val | Bad ref)", "A", "a.name()"},
    {"A: Any val", "(Bad val | Bad ref)", "a.name()"},
    // A can't have any type.
    {"A: (Act tag & Safe tag)", "A", "a.name()"},
    {"A: (Safe tag & Act tag)", "A", "a.name()"},
    {"A: Act tag", "A", "iftype A <: Safe tag then a.name() end"},
    // lookup gives one of the behaviours for these.
    {"A: ((Act tag | Safe tag) & (Act2 tag | Safe tag))", "A", "a.name()"},
    {"A: ((Safe tag | Act tag) & (Safe tag | Act2 tag))", "A", "a.name()"},
    {"A: ((Act tag | Safe tag) & (Bad2 tag | Safe tag))", "A", "a.name()"},
    {"A: ((Act tag | Safe tag) & (Act2 tag | Safe tag))", "A", "a.>name()"},
    // Only a trait with a noalloc function is left.
    {"A: ((SafeTrait | Bad tag) & (SafeTrait | Bad2 tag))", "A", "a.name()"},
    {"A: ((Bad tag | SafeTrait) & (Bad2 tag | SafeTrait))", "A", "a.>name()"},
    {"A: ((Act tag | SafeTrait) & (Act2 tag | SafeTrait))", "A", "a.name()"},
    {"A: ((SafeTrait | Bad tag) & Named)", "A", "a.name()"},
    {"A: (Named & (Bad tag | SafeTrait))", "A", "a.name()"},
    {"A: (BeNamed & (Act tag | SafeTrait))", "A", "a.name()"},
    {"A: ((SafeTrait | Act tag) & (Bad tag | SafeTrait))", "A", "a.name()"},
    {"A: (SafeTrait | Bad tag)", "A",
      "iftype A <: (SafeTrait | Bad2 tag) then a.name() end"},
    {"A: ((SafeTrait | Bad tag) & (Safe tag | SafeTrait))", "A", "a.name()"},
    // A is a SafeTrait, so what B! can be doesn't matter.
    {"B: Named, A: (SafeTrait & B!)", "A", "a.name()"},
    {"B: Named, A: (B! & SafeTrait)", "A", "a.name()"},
    // Bad and Generic have no `other`.
    {"A: ((Bad tag | Safe tag) & (Other | Safe tag))", "A", "a.name()"},
    {"X: Any val, A: ((Generic[X] tag | Safe tag) & (Other | Safe tag))", "A",
      "a.name()"},
    {"X: Any val, A: ((Safe tag | Other) & (Safe tag | Generic[X] tag))", "A",
      "a.name()"},
    // X is U8, so a GenericU16 isn't a GenericTrait[X].
    {"X: U8, A: ((GenericU16 tag | Safe tag) & "
      "(GenericTrait[X] | Safe tag))", "A", "a.name()"},
    {"X: U8, A: ((Safe tag | GenericTrait[X]) & "
      "(Safe tag | GenericU16 tag))", "A", "a.name()"}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(std::string(c.typeparams) + " " + c.type + " " + c.body);
    DO(test_compile(noalloc_call_program(c.typeparams, c.type, c.body).c_str(),
      "verify"));
    TearDown();
    SetUp();
  }
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallOnConstraintThatAllowsTypesError)
{
  const char* not_noalloc =
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method";
  const char* behaviour =
    "a 'noalloc' method cannot call a behaviour, because calling one sends a "
    "message";

  struct { const char* typeparams; const char* type; const char* body;
    const char* error; } cases[] =
  {
    {"A: ((Safe | Bad) & (Safe | Bad))", "A", "a.name()", not_noalloc},
    {"A: ((Safe | Bad3) & (Safe | Named ref))", "A", "a.name()", not_noalloc},
    {"A: ((Safe | Bad) & (Safe | Bad2 | Bad))", "A", "a.name()", not_noalloc},
    {"A: ((Safe val | Bad ref) & (Safe val | Bad #any))", "A", "a.name()",
      not_noalloc},
    // B! is a Bad tag if B is a Bad iso, although no type is both a Bad iso and
    // a Bad tag.
    {"B: (Bad iso | Safe val), A: ((Bad tag | Safe val) & B!)", "A",
      "a.name()", not_noalloc},
    {"A: ((Act tag | Safe tag) & (Act tag | Safe tag))", "A", "a.name()",
      behaviour},
    {"A: ((Act tag | Safe tag) & (Act tag | Safe tag))", "A", "a.>name()",
      behaviour},
    {"A: Act tag", "A", "a.name()", behaviour},
    {"A: (SafeTrait | Act tag)", "A", "a.name()", behaviour},
    {"A: (Act tag | SafeTrait)", "A", "a.name()", behaviour},
    // SafeAct's behaviour implements SafeTrait's function.
    {"A: ((SafeAct tag | SafeTag tag) & SafeTrait)", "A", "a.name()",
      behaviour},
    {"A: ((SafeAct tag | Bad tag) & (SafeTrait | Bad2 tag))", "A", "a.name()",
      behaviour},
    {"A: (SafeTrait & (SafeAct tag | SafeTag tag))", "A", "a.name()",
      behaviour},
    {"A: ((SafeTag tag | SafeAct tag) & SafeTrait)", "A", "a.name()",
      behaviour},
    {"A: (SafeTrait & (Named | SafeAct tag))", "A", "a.name()", behaviour},
    {"A: ((SafeTrait | Bad3 tag) & (Named | SafeTrait))", "A", "a.name()",
      not_noalloc},
    {"A: ((Named | SafeTrait) & (Bad3 tag | SafeTrait))", "A", "a.name()",
      not_noalloc},
    {"A: ((Named | Bad tag) & (Named | Bad2 tag))", "A", "a.name()",
      not_noalloc},
    {"A: ((SafeTrait | Bad tag) & (SafeTrait | Bad tag))", "A", "a.name()",
      not_noalloc},
    {"A: ((Generic[U8] tag | Bad tag) & (Generic[U16] tag | Bad tag | "
      "Generic[U8] tag))", "A", "a.name()", not_noalloc},
    {"A: ((Generic[U8] tag | Generic[U16] tag) & "
      "(Generic[U16] tag | Generic[U8] tag | Bad tag))", "A", "a.name()",
      not_noalloc},
    // A can only be an Act, although lookup finds a function.
    {"A: ((Bad tag | Act tag) & Act tag)", "A", "a.name()", behaviour},
    {"A: ((Act tag | Bad tag) & Act tag)", "A", "a.name()", behaviour},
    {"A: (Act tag & (Bad tag | Act tag))", "A", "a.>name()", behaviour},
    {"A: ((Bad tag | Act tag) & (Act tag | Bad2 tag))", "A", "a.name()",
      behaviour},
    {"B: (SafeTrait & SafeAct tag), A: ((B! | Safe tag) & (B! | Bad2 tag))",
      "A", "a.name()", behaviour},
    {"A: ((Safe tag | Act tag) & (Act tag | Bad2 tag))", "A", "a.name()",
      behaviour},
    {"A: ((SafeTrait | Bad2 tag) & (SafeAct tag | Bad tag))", "A", "a.>name()",
      behaviour},
    {"A: (SafeAct tag & SafeTrait)", "A", "a.name()", behaviour},
    // lookup gives SafeTrait's function for B, but B is always a SafeAct.
    {"B: (SafeTrait & SafeAct tag), A: ((B! | Bad tag) & (B! | Bad2 tag))", "A",
      "a.name()", behaviour},
    {"B: (SafeTrait & SafeAct tag), A: ((B! | Act tag) & (B! | Act2 tag))", "A",
      "a.name()", behaviour},
    {"B: (SafeTrait & SafeAct tag), A: ((Act tag | B!) & (Act2 tag | B!))", "A",
      "a.>name()", behaviour},
    // HasOther has an `other`, and X can be U16.
    {"X: Any val, A: ((HasOther[X] tag | Safe tag) & (Other | Safe tag))", "A",
      "a.name()", not_noalloc},
    {"X: Any val, A: ((GenericU16 tag | Safe tag) & "
      "(GenericTrait[X] | Safe tag))", "A", "a.name()", not_noalloc},
    {"X: U16, A: ((GenericU16 tag | Safe tag) & "
      "(GenericTrait[X] | Safe tag))", "A", "a.name()", not_noalloc},
    // An iftype doesn't change what A can be in its else.
    {"A: (SafeTrait & (SafeAct tag | SafeTag tag))", "A",
      "iftype A <: SafeAct tag then None else a.name() end", behaviour}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(std::string(c.typeparams) + " " + c.type + " " + c.body);
    const char* errs[] = {c.error, NULL};
    DO(test_expected_errors(
      noalloc_call_program(c.typeparams, c.type, c.body).c_str(), "expr",
      errs));
    TearDown();
    SetUp();
  }
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallOnConstraintWithOtherTypeArgError)
{
  // An object can be an ArgP and an ArgAny. ArgP's method doesn't accept U8.
  DO(test_expected_error_with_frame(noalloc_call_program(
    "A: (ArgP & (ArgAny | Bad2))", "A", "a.arg[U8]()").c_str(), "expr",
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method",
    "this method doesn't accept the type arguments of the call"));

  // When both unions are symmetric 2-arm mixed unions, canonical ordering
  // picks the same failing member in both written & orders.
  const char* orders[] =
  {
    "A: ((ArgP | Bad) & (ArgAny | Bad2))",
    "A: ((ArgAny | Bad2) & (ArgP | Bad))"
  };

  for(const char* tp : orders)
  {
    SCOPED_TRACE(tp);
    TearDown();
    SetUp();
    DO(test_expected_error_with_frame(noalloc_call_program(
      tp, "A", "a.arg[U8]()").c_str(), "expr",
      "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method",
      "this method is not marked 'noalloc'"));
  }
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallOnConstraintErrorNamesPossibleType)
{
  // A can be a Bad3, but not a Bad or a Bad2.
  std::string src = noalloc_call_program(
    "A: ((Bad | Named tag) & (Bad2 | Named tag))", "A", "a.name()");

  DO(test_expected_error_with_frame(src.c_str(), "expr",
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method",
    "this method is not marked 'noalloc'"));

  size_t named = src.find("  fun tag name()\n", src.find("trait tag Named"));
  size_t line = std::count(src.begin(), src.begin() + named, '\n') + 1;
  errormsg_t* e = errors_get_first(opt.check.errors);
  ASSERT_NE((errormsg_t*)NULL, e->frame);
  ASSERT_EQ(line, e->frame->line);
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallOnConstraintWithActorItCannotRun)
{
  // The constraints name an actor with a behaviour, but the object can't be
  // that actor where the call is.
  struct { const char* typeparams; const char* body; } cases[] =
  {
    {"B: SafeTag tag, A: ((Act tag | B!) & (Safe tag | B!))", "a.name()"},
    {"X: U8, A: (SafeG[X] & (ActG tag | ClassG tag))", "a.name()"},
    {"X: (U8 | U32), A: (SafeG[X] & (ActG tag | ClassG tag))", "a.name()"},
    {"X: (U8 | U32), A: ((ClassG tag | ActG tag) & SafeG[X])", "a.name()"}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(std::string(c.typeparams) + " " + c.body);
    std::string src = noalloc_call_program(c.typeparams, "A", c.body) +
      "\ntrait tag SafeG[T]\n"
      "  fun \\noalloc\\ tag name()\n"
      "actor ActG is SafeG[U16]\n"
      "  be \\noalloc\\ name() => None\n"
      "class ClassG is SafeG[U8]\n"
      "  fun \\noalloc\\ tag name() => None";
    DO(test_compile(src.c_str(), "verify"));
    TearDown();
    SetUp();
  }
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallOnConstraintWithManyUnions)
{
  // Every type can be each of the interfaces, so there are at least 2^count
  // ways to take one from each union. With a count of 12, 2^12 = 4096 exceeds
  // the per-site branch budget (1024). All-concrete unions expand before mixed
  // unions, and purely abstract unions expand last (and can be skipped once a
  // branch already holds). When multi-union expansion hits the budget before
  // reaching a leaf, the check stops as indeterminate and rejects the call.
  const char* not_noalloc =
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method";
  const char* behaviour =
    "a 'noalloc' method cannot call a behaviour, because calling one sends a "
    "message";
  const char* indet_frame =
    "could not determine whether the called method is 'noalloc' for the "
    "receiver's type";
  const char* not_marked_frame = "this method is not marked 'noalloc'";

  enum union_kind { U_NO_NAME, U_NAME, U_BE_NAME, U_CLASS_TOO, U_BE_CLASS_TOO };

  std::string extra_ifaces;

  for(int i = 0; i < 24; i++)
  {
    std::string is = std::to_string(i);
    extra_ifaces += "\ninterface tag J" + is +
      "\ninterface tag N" + is + "\n  fun tag name()" +
      "\ninterface tag B" + is + "\n  be name()";
  }

  auto build_unions = [](union_kind kind, int count) -> std::string
  {
    std::string out;

    for(int i = 0; i < count; i++)
    {
      std::string a = std::to_string(2 * i);
      std::string b = std::to_string(2 * i + 1);

      switch(kind)
      {
        case U_NO_NAME:
          out += "(J" + a + " | J" + b + ") & ";
          break;

        case U_NAME:
          out += "(N" + a + " | N" + b + ") & ";
          break;

        case U_BE_NAME:
          out += "(B" + a + " | B" + b + ") & ";
          break;

        case U_CLASS_TOO:
          out += "(N" + a + " | N" + b + " | NoName tag) & ";
          break;

        case U_BE_CLASS_TOO:
          out += "(B" + a + " | B" + b + " | NoName tag) & ";
          break;
      }
    }

    return out;
  };

  struct { const char* first; union_kind kind; int count; const char* rest;
    const char* error; const char* frame; } cases[] =
  {
    {"", U_NO_NAME, 12, "(Safe tag | Bad tag) & (Safe tag | Bad2 tag)",
      NULL, NULL},
    {"", U_NO_NAME, 12, "(Act tag | Safe tag) & (Act2 tag | Safe tag)",
      NULL, NULL},
    {"", U_NAME, 12, "(Safe tag | Bad tag) & (Safe tag | Bad2 tag)",
      NULL, NULL},
    {"", U_NAME, 3, "(Safe tag | SafeTag tag | Bad tag) & "
      "(Safe tag | SafeTag tag | Bad2 tag)", NULL, NULL},
    {"", U_NAME, 12, "(Safe tag | SafeTag tag | Bad tag) & "
      "(Safe tag | SafeTag tag | Bad2 tag)", NULL, NULL},
    {"", U_CLASS_TOO, 3, "(Safe tag | SafeTag tag | Bad tag) & "
      "(Safe tag | SafeTag tag | Bad2 tag)", NULL, NULL},
    {"", U_CLASS_TOO, 12, "(Safe tag | SafeTag tag | Bad tag) & "
      "(Safe tag | SafeTag tag | Bad2 tag)", NULL, NULL},
    {"", U_NAME, 3, "(Act tag | Safe tag | SafeTag tag) & "
      "(Act2 tag | Safe tag | SafeTag tag)", NULL, NULL},
    {"", U_NAME, 12, "(Act tag | Safe tag | SafeTag tag) & "
      "(Act2 tag | Safe tag | SafeTag tag)", NULL, NULL},
    {"", U_BE_NAME, 3, "(Act tag | Safe tag | SafeTag tag) & "
      "(Act2 tag | Safe tag | SafeTag tag)", NULL, NULL},
    {"", U_BE_NAME, 12, "(Act tag | Safe tag | SafeTag tag) & "
      "(Act2 tag | Safe tag | SafeTag tag)", NULL, NULL},
    {"", U_BE_CLASS_TOO, 12, "(Act tag | Safe tag | SafeTag tag) & "
      "(Act2 tag | Safe tag | SafeTag tag)", NULL, NULL},
    {"SafeTrait & ", U_NAME, 3, "(SafeAct tag | SafeTag tag)", behaviour, NULL},
    {"", U_NAME, 3, "SafeTrait & (SafeAct tag | SafeTag tag)", behaviour, NULL},
    {"SafeTrait & ", U_NAME, 12, "(SafeAct tag | SafeTag tag)",
      not_noalloc, indet_frame},
    {"", U_NAME, 12, "SafeTrait & (SafeAct tag | SafeTag tag)",
      not_noalloc, indet_frame},
    {"SafeTrait & ", U_NAME, 12, "SafeTrait", NULL, NULL},
    {"SafeTrait & ", U_CLASS_TOO, 12, "SafeTrait", not_noalloc, indet_frame},
    {"(Act tag | SafeAct tag) & ", U_NO_NAME, 3,
      "(SafeAct tag | SafeTag tag) & SafeTrait", behaviour, NULL},
    {"(Act tag | SafeAct tag) & ", U_NO_NAME, 12,
      "(SafeAct tag | SafeTag tag) & SafeTrait", behaviour, NULL},
    {"", U_NAME, 3, "Bad2 tag", NULL, NULL},
    {"", U_NAME, 12, "Bad2 tag", not_noalloc, not_marked_frame},
    {"Bad2 tag & ", U_NAME, 12, "Bad2 tag", not_noalloc, not_marked_frame}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(std::string(c.first) + std::to_string(c.count) + ":" +
      std::to_string((int)c.kind) + ":" + c.rest);
    std::string constraint = std::string("A: (") + c.first +
      build_unions(c.kind, c.count) + c.rest + ")";
    std::string src = noalloc_call_program(constraint.c_str(), "A", "a.name()")
      + extra_ifaces;

    if(c.error == NULL)
    {
      DO(test_compile(src.c_str(), "verify"));
    } else if(c.frame != NULL) {
      DO(test_expected_error_with_frame(src.c_str(), "expr", c.error, c.frame));
    } else {
      const char* errs[] = {c.error, NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }

    TearDown();
    SetUp();
  }

  // Repeated identical union members in `&` deduplicate before branch
  // splitting, so 12 copies of `(N0 | N1 | NoName tag)` with `SafeTrait` do
  // not hit the 1024-combination cutoff.
  std::string dup_constraint = "A: (SafeTrait & ";

  for(int i = 0; i < 12; i++)
    dup_constraint += "(N0 | N1 | NoName tag) & ";

  dup_constraint += "SafeTrait)";
  std::string dup_src = noalloc_call_program(dup_constraint.c_str(), "A",
    "a.name()") + extra_ifaces;
  DO(test_compile(dup_src.c_str(), "verify"));
}

TEST_F(NoAllocVirtualCallTest,
  NoAllocCallOnConstraintOrderIndependenceAndBudget)
{
  const char* not_noalloc =
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method";

  std::string ifaces;
  std::string abs_fwd, abs_rev;
  std::string mix_fwd, mix_rev;

  for(int i = 0; i < 12; i++)
  {
    std::string a = "P" + std::to_string(2 * i);
    std::string b = "P" + std::to_string(2 * i + 1);
    ifaces += "\ninterface tag " + a + "\n  fun tag name()\ninterface tag " + b
      + "\n  fun tag name()";
    abs_fwd += "(" + a + " | " + b + ") & ";
    mix_fwd += "(" + a + " | " + b + " | NoName tag) & ";
  }

  for(int i = 11; i >= 0; i--)
  {
    std::string a = "P" + std::to_string(2 * i);
    std::string b = "P" + std::to_string(2 * i + 1);
    abs_rev += "(" + b + " | " + a + ") & ";
    mix_rev += "(NoName tag | " + b + " | " + a + ") & ";
  }

  std::string big_iface_union = "(";

  for(int i = 0; i < 20; i++)
  {
    if(i > 0)
      big_iface_union += " | ";

    big_iface_union += "P" + std::to_string(i);
  }

  big_iface_union += ")";

  std::string cap_unions;
  std::string tp_unions;
  std::string neg_tp_unions;
  std::string alias_unions;

  for(int i = 0; i < 12; i++)
  {
    std::string p = "P" + std::to_string(2 * i);
    std::string q = "P" + std::to_string(2 * i + 1);
    cap_unions += "((#read | " + p + ") & (#send | " + q + ")) & ";
    tp_unions += "(B | " + p + ") & ";
    neg_tp_unions += "(B | " + p + " | " + q + ") & ";
    alias_unions += "((P0 & WrapConcrete) | " + p + " | " + q + ") & ";
  }

  // Settled branches pass in both & orders (concrete/trait first vs strictly
  // last); mixed unions, concrete-containing aliases/typeparams, and cyclic
  // typeparams are not purely abstract and hit cutoff in both & orders.
  struct { std::string tp; bool compiles; } settled_cases[] =
  {
    {"A: (Safe tag & " + mix_fwd + "Safe tag)", true},
    {"A: (" + mix_rev + "Safe tag)", true},
    {"A: (SafeTrait & " + abs_fwd + "SafeTrait)", true},
    {"A: (" + abs_rev + "SafeTrait)", true},
    {"A: (SafeTrait & " + cap_unions + "SafeTrait)", true},
    {"B: (P1 | P2), A: (SafeTrait & " + tp_unions + "SafeTrait)", true},
    {"A: ((SafeTrait | Safe tag) & " + big_iface_union + ")", true},
    {"A: (" + big_iface_union + " & (SafeTrait | Safe tag))", true},
    {"A: ((SafeTrait | Safe tag) & " + abs_fwd + "SafeTrait)", true},
    {"A: (" + abs_fwd + "(SafeTrait | Safe tag))", true},
    {"A: (SafeTrait & " + mix_fwd + "SafeTrait)", false},
    {"A: (" + mix_rev + "SafeTrait)", false},
    // Non-abstract wrappers must not skip expansion.
    {"B: (P1 | NoName tag), A: (SafeTrait & " + neg_tp_unions + "SafeTrait)",
      false},
    {"B: D, D: B, A: (SafeTrait & " + neg_tp_unions + "SafeTrait)", false},
    {"A: (SafeTrait & " + alias_unions + "SafeTrait)", false}
  };

  for(const auto& c : settled_cases)
  {
    SCOPED_TRACE(c.tp);
    std::string src = noalloc_call_program(c.tp.c_str(), "A", "a.name()") +
      ifaces + "\ntype WrapConcrete is (P1 | NoName tag)";

    if(c.compiles)
    {
      DO(test_compile(src.c_str(), "verify"));
    } else {
      DO(test_expected_error_with_frame(src.c_str(), "expr", not_noalloc,
        "could not determine whether the called method is 'noalloc' for the "
        "receiver's type"));
    }

    TearDown();
    SetUp();
  }

  // Regular lambda types are purely abstract and pass in both &/| orders.
  std::string lam_fwd = "A: (SafeTrait";
  std::string lam_rev = "A: (";

  for(int i = 0; i < 12; i++)
  {
    std::string p = "P" + std::to_string(i);
    lam_fwd += " & (" + p + " | {(U8): None} tag)";
  }

  for(int i = 11; i >= 0; i--)
  {
    std::string p = "P" + std::to_string(i);
    lam_rev += "({(U8): None} tag | " + p + ") & ";
  }

  lam_fwd += ")";
  lam_rev += "SafeTrait)";

  for(const std::string& tp : {lam_fwd, lam_rev})
  {
    SCOPED_TRACE(tp);
    std::string src = noalloc_call_program(tp.c_str(), "A", "a.name()") +
      ifaces;
    DO(test_compile(src.c_str(), "verify"));
    TearDown();
    SetUp();
  }

  // Reordering `&` inside a repeated compound union arm must preserve arm
  // deduplication and stay within the 10-union (2^10 = 1024) budget, while a
  // genuinely distinct 2-arm union exceeds 1024 (2^11 = 2048) and fails.
  std::string u10;

  for(int i = 0; i < 10; i++)
  {
    std::string a = "P" + std::to_string(2 * i);
    std::string b = "P" + std::to_string(2 * i + 1);
    u10 += "(" + a + " | " + b + ") & ";
  }

  struct { const char* arm; bool compiles; } dedup_cases[] =
  {
    {"((P20 & P21) | (P20 & P21))", true},
    {"((P20 & P21) | (P21 & P20))", true},
    {"((P20 & P21) | (P22 & P23))", false}
  };

  for(const auto& dc : dedup_cases)
  {
    SCOPED_TRACE(dc.arm);
    std::string tp = std::string("A: (Bad2 tag & ") + u10 + dc.arm + ")";
    std::string src = noalloc_call_program(tp.c_str(), "A", "a.name()") +
      ifaces;

    if(dc.compiles)
    {
      DO(test_compile(src.c_str(), "verify"));
    } else {
      const char* errs[] = {not_noalloc, NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }

    TearDown();
    SetUp();
  }

  // Distinct modifier scopes (`X!` vs `Y0!..Y9!`) with identical union bodies
  // must produce the same result in both `&` orders.
  std::string mod_y_params;
  std::string mod_y_refs;

  for(int i = 0; i < 10; i++)
  {
    std::string y = "Y" + std::to_string(i);
    mod_y_params += y + ": (Bad tag | Bad val), ";

    if(i > 0)
      mod_y_refs += " & ";

    mod_y_refs += y + "!";
  }

  for(const std::string& order : {
    mod_y_refs + " & X!",
    "X! & " + mod_y_refs})
  {
    SCOPED_TRACE(order);
    std::string tp = "T: Any #any, " + mod_y_params +
      "X: (T & (Bad tag | Bad val)), A: (" + order + ")";
    std::string src = noalloc_call_program(tp.c_str(), "A",
      "iftype T <: Bad iso then a.name() end");
    DO(test_compile(src.c_str(), "verify"));
    TearDown();
    SetUp();
  }

  // Whole-branch refutation with multiple concrete members: every pair is
  // satisfiable on its own, so refutation requires checking all members
  // together in both `&` orders.
  const char* pair_defs =
    "\ntrait tag Has1[T: Any val]"
    "\ntrait tag Has2[T: Any val]"
    "\nclass Pair[T1: Any val, T2: Any val] is (Has1[T1] & Has2[T2])"
    "\n  fun tag name() => None";

  for(const char* tp : {
    "X: Any val, Y: Any val, Z: Any val, A: ((Safe tag | "
      "(Pair[X, Y] tag & Pair[Z, Z] tag & Has1[U8] & Has2[U16])) & Named)",
    "X: Any val, Y: Any val, Z: Any val, A: ((Safe tag | "
      "(Pair[Z, Z] tag & Pair[X, Y] tag & Has2[U16] & Has1[U8])) & Named)"})
  {
    SCOPED_TRACE(tp);
    std::string src = noalloc_call_program(tp, "A", "a.name()") + pair_defs;
    DO(test_compile(src.c_str(), "verify"));
    TearDown();
    SetUp();
  }

  // Viewpoint `P->` around a modifier `&` diamond with a `\noalloc\` trait
  // leaf: depth 7 compiles, while depth 10 exceeds the modifier expansion
  // limit.
  for(int depth : {7, 10})
  {
    SCOPED_TRACE(depth);
    std::string ds = std::to_string(depth);
    std::string src =
      "trait box HasM\n  fun \\noalloc\\ tag m() => None\n"
      "class C1 is HasM\n"
      "class Host[P: C1 #read, A" + ds + ": HasM, B" + ds + ": HasM";

    for(int i = depth - 1; i >= 0; i--)
    {
      std::string ns = std::to_string(i + 1);
      std::string body = "(A" + ns + "! & B" + ns + "!)";
      src += ", A" + std::to_string(i) + ": " + body;

      if(i > 0)
        src += ", B" + std::to_string(i) + ": " + body;
    }

    src +=
      "]\n"
      "  fun \\noalloc\\ box run(x: P->A0) => x.m()\n";

    if(depth == 7)
    {
      DO(test_compile(src.c_str(), "verify"));
    } else {
      DO(test_expected_error_with_frame(src.c_str(), "expr", not_noalloc,
        "could not determine whether the called method is 'noalloc' for the "
        "receiver's type"));
    }

    TearDown();
    SetUp();
  }

  // Distinct anonymous concrete classes (one `\noalloc\`, one not) in a union
  // must not be merged in either `if`/`else` order.
  for(const char* branch : {"if c then a else b end",
    "if c then b else a end"})
  {
    SCOPED_TRACE(branch);
    std::string src =
      "class Box\n"
      "primitive Runner\n"
      "  fun \\noalloc\\ run(c: Bool) =>\n"
      "    let a = object fun \\noalloc\\ f() => None end\n"
      "    let b = object fun f() => Box end\n"
      "    (";
    src += branch;
    src += ").f()\n";
    const char* errs[] = {not_noalloc, NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
    TearDown();
    SetUp();
  }

  // Standalone memoization must distinguish `self` when a method's type
  // parameter constraint references `this->` in both arm orders.
  for(const char* u_order : {"U[A, B]", "U[B, A]"})
  {
    SCOPED_TRACE(u_order);
    std::string src =
      "class C\n"
      "interface Hold[T]\n"
      "  fun hold(x: T)\n"
      "class HoldV\n"
      "  fun hold(x: C val) => None\n"
      "trait HasNoAlloc\n"
      "  fun \\noalloc\\ box f[T: Hold[this->C ref] ref](): U32\n"
      "trait NonNoAlloc\n"
      "  fun box f[T: Any #any](): U32\n"
      "type U[X, Y] is (X | Y)\n"
      "primitive Caller\n"
      "  fun \\noalloc\\ run[\n"
      "    P: C ref,\n"
      "    M: (HasNoAlloc #read & NonNoAlloc #read),\n"
      "    A: M val,\n"
      "    B: M ref\n"
      "  ](x: P->";
    src += u_order;
    src += "): U32 =>\n    x.f[HoldV ref]()\n";
    const char* errs[] = {not_noalloc, NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
    TearDown();
    SetUp();
  }

  // Standalone memoization must not cache a branch whose refutation depended
  // on an outer type parameter (`P`'s constraint) and reuse it under `Z` where
  // `P` is not in scope. Both `(P | Z)` and `(Z | P)` must fail `\noalloc\`.
  for(const char* outer : {"(P | Z)", "(Z | P)"})
  {
    SCOPED_TRACE(outer);
    std::string full =
      "class Box\n"
      "trait tag T[X]\n"
      "class Safe\n  fun \\noalloc\\ tag name() => None\n"
      "class Bad is T[Safe tag]\n"
      "  fun tag name() => Box\n"
      "primitive Runner\n"
      "  fun \\noalloc\\ run[P: (W | Safe tag), W: (Bad tag & T[P]), Z: W, "
      "A: " + std::string(outer) + "](a: A) =>\n"
      "    a.name()\n";
    const char* errs[] = {not_noalloc, NULL};
    DO(test_expected_errors(full.c_str(), "expr", errs));
    TearDown();
    SetUp();
  }

  // Flat union of 32 distinct concrete classes compiles cleanly end-to-end.
  std::string many_safe_defs;
  std::string many_safe_union = "(";

  for(int i = 0; i < 32; i++)
  {
    std::string cls = "S" + std::to_string(i);
    many_safe_defs += "\nclass " + cls +
      "\n  fun \\noalloc\\ tag name() => None";

    if(i > 0)
      many_safe_union += " | ";

    many_safe_union += cls + " tag";
  }

  many_safe_union += ")";
  std::string big_single = noalloc_call_program(
    ("A: " + many_safe_union).c_str(), "A", "a.name()") + many_safe_defs;
  DO(test_compile(big_single.c_str(), "verify"));
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallOnConstraintThatRulesOutTypesWithThis)
{
  // `this` in the constraint of T is a val in both calls. In `run`, it's
  // `this->A`. In `run_union`, it's the member of the union that has the
  // method. So T has to make a C val, and a MakeC does.
  const char* src =
    "class C\n"
    "\n"
    "interface Make[T]\n"
    "  fun make(): T\n"
    "\n"
    "class MakeC\n"
    "  let c: C val = C\n"
    "  fun make(): C val => c\n"
    "\n"
    "class Safe\n"
    "  fun \\noalloc\\ box f[T: Make[this->C ref] ref](): None => None\n"
    "\n"
    "class Safe2\n"
    "  fun \\noalloc\\ box f[T: Make[this->C ref] ref](): None => None\n"
    "\n"
    "class Bad\n"
    "  fun box f[T: Make[this->C ref] ref](): None => None\n"
    "\n"
    "class Bad2\n"
    "  fun box f[T: Make[this->C ref] ref](): None => None\n"
    "\n"
    "class Caller[A: ((Safe | Bad) & (Safe | Bad2))]\n"
    "  let a: A\n"
    "  new create(a': A) => a = consume a'\n"
    "  fun \\noalloc\\ val run(): None => a.f[MakeC ref]()\n"
    "\n"
    "primitive UnionCaller\n"
    "  fun \\noalloc\\ run_union[A: ((Safe val | Bad val) &\n"
    "    (Safe val | Bad2 val))](x: (A | Safe2 val)): None => x.f[MakeC ref]()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "verify"));
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallsUnionWhoseMembersRunNoAllocSpecializations)
{
  // work[U8] runs a noalloc specialization on each member.
  const char* src =
    "trait val A\n"
    "  fun \\noalloc\\ work[T: Any val](x: T): USize iftype T <: U8\n"
    "  fun work[T: Any val](x: T): USize\n"
    "\n"
    "trait val B\n"
    "  fun \\noalloc\\ work[T: Any val](x: T): USize iftype T <: U8\n"
    "  fun work[T: Any val](x: T): USize\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ f(u: (A | B)): USize => u.work[U8](1)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) => None";

  DO(test_compile(src, "verify"));
}

// --- LTO pass tests ---

static void noalloc_diag_handler(const llvm::DiagnosticInfo *DI, void *context)
{
  if(DI->getSeverity() != llvm::DS_Error)
    return;

  std::string message;
  llvm::raw_string_ostream stream(message);
  llvm::DiagnosticPrinterRawOStream printer(stream);
  DI->print(printer);
  stream.flush();
  static_cast<std::vector<std::string>*>(context)->push_back(message);
}

TEST_F(NoAllocVirtualCallTest, EqOfPattern)
{
  // A match runs the eq method of a value in a pattern, so the rule for a call
  // counts.
  struct { const char* pattern; bool accepted; } cases[] = {
    {"i", false}, {"(i)", false}, {"(U8(1), i)", false}, {"u", false},
    {"n", true}, {"c", true}, {"5", true}, {"let x: I if false", true}};

  for(auto& c : cases)
  {
    std::string pattern = c.pattern;
    std::string operand = (pattern == "5") ? "U8(5)" :
      (pattern[0] == '(') && (pattern[1] == 'U') ? "(U8(1), i)" :
      (pattern == "n") ? "n" : (pattern == "c") ? "c" :
      (pattern == "u") ? "u" : "i";
    std::string src = std::string(
      "interface val I\n"
      "  fun eq(that: I): Bool\n"
      "trait val N\n"
      "  fun \\noalloc\\ eq(that: N): Bool\n"
      "class val C\n"
      "  new val create() => None\n"
      "  fun eq(that: C): Bool => true\n"
      "class val D\n"
      "  new val create() => None\n"
      "  fun eq(that: (C | D)): Bool => true\n"
      "class val E\n"
      "  new val create() => None\n"
      "  fun eq(that: (D | E)): Bool => true\n"
      "type U is (D | E)\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(i: I, n: N, c: C, u: U): Bool =>\n"
      "    match ") + operand + "\n"
      "    | " + pattern + " => true\n"
      "    else false end\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    if(c.accepted)
    {
      DO(test_compile(src.c_str(), "expr"));
    } else {
      TEST_ERRORS_1(src.c_str(),
        "a 'noalloc' method cannot make a virtual call to a non-'noalloc' "
        "method");
    }
  }
}

class NoAllocLTOTest : public PassTest
{
protected:
  static constexpr const char* virtual_call_text =
    "', which a virtual call can run";

  // The messages of the allocation violations the last run_noalloc_check
  // diagnosed.
  std::vector<std::string> errors;

  // Run NoAllocCheck on the in-memory module. Returns true if any allocation
  // violation was diagnosed (i.e., the pass emitted a DS_Error).
  bool run_noalloc_check()
  {
    auto module = llvm::unwrap(compile->module);

    for(auto &function : *module)
    {
      if(!function.isDeclaration())
        function.setLinkage(llvm::GlobalValue::ExternalLinkage);
    }

    errors.clear();
    auto &ctx = module->getContext();
    ctx.setDiagnosticHandlerCallBack(noalloc_diag_handler, &errors);

    EXPECT_TRUE(pony_specific_opt(compile));

    llvm::PassBuilder PB;
    llvm::LoopAnalysisManager LAM;
    llvm::FunctionAnalysisManager FAM;
    llvm::CGSCCAnalysisManager CGAM;
    llvm::ModuleAnalysisManager MAM;

    FAM.registerPass([&] { return PB.buildDefaultAAPipeline(); });

    PB.registerModuleAnalyses(MAM);
    PB.registerCGSCCAnalyses(CGAM);
    PB.registerFunctionAnalyses(FAM);
    PB.registerLoopAnalyses(LAM);
    PB.crossRegisterProxies(LAM, FAM, CGAM, MAM);

    llvm::CGSCCPassManager CGPM;
    // LTO inlines the calls that ponyc leaves to it. This is the order of
    // ThinLTO: full LTO inlines in the whole module before HeapToStack.
    CGPM.addPass(llvm::InlinerPass());
    CGPM.addPass(pony::HeapToStack());

    llvm::ModulePassManager MPM;
    MPM.addPass(
      llvm::createModuleToPostOrderCGSCCPassAdaptor(std::move(CGPM)));
    MPM.addPass(pony::NoAllocCheck());
    MPM.run(*module, MAM);

    ctx.setDiagnosticHandlerCallBack(nullptr, nullptr);

    return !errors.empty();
  }

  bool runtime_function_is_declaration(const char* name)
  {
    auto function = llvm::unwrap(compile->module)->getFunction(name);
    return (function != nullptr) && function->isDeclaration();
  }

  // Whether a function whose name contains `caller` calls the runtime
  // function `name`. Codegen declares some runtime functions in every
  // program, and builtin calls some of them, so neither a declaration nor a
  // call somewhere in the program shows that the code under test reaches one.
  bool runtime_function_is_called_from(const char* name, const char* caller)
  {
    auto function = llvm::unwrap(compile->module)->getFunction(name);
    if(function == nullptr)
      return false;

    for(auto user : function->users())
    {
      auto call = llvm::dyn_cast<llvm::CallBase>(user);
      if((call != nullptr) && (call->getCalledFunction() == function) &&
        call->getFunction()->getName().contains(caller))
        return true;
    }

    return false;
  }

  std::string errors_text()
  {
    std::string text;
    for(auto &message : errors)
      text += message + "\n";
    return text;
  }

  // True when at least one violation was diagnosed and every message ends
  // with "performs <description>". This ignores the name of a function that a
  // virtual call can run.
  bool all_errors_report(const char* description)
  {
    std::string suffix = std::string("performs ") + description;

    for(std::string message : errors)
    {
      size_t end = message.find(virtual_call_text);

      if(end != std::string::npos)
        message.erase(message.rfind(" in '", end),
          end + strlen(virtual_call_text) - message.rfind(" in '", end));

      if((message.size() < suffix.size()) ||
        (message.compare(message.size() - suffix.size(), suffix.size(),
          suffix) != 0))
        return false;
    }

    return !errors.empty();
  }

  // True when at least one violation was diagnosed and each one is in a
  // function that a virtual call can run.
  bool all_errors_are_behind_virtual_calls()
  {
    for(auto &message : errors)
    {
      if(message.find(virtual_call_text) == std::string::npos)
        return false;
    }

    return !errors.empty();
  }

  // Check a program without violations, except that its `\noalloc\` methods
  // put a number of up to 32 bits in an object. A 64-bit target stores such a
  // number in the pointer. A 32-bit target allocates a box for it.
  void check_small_number_in_object()
  {
    bool violations = run_noalloc_check();

    if(target_is_ilp32(opt.triple))
      EXPECT_TRUE(all_errors_report("a heap allocation")) << errors_text();
    else
      EXPECT_FALSE(violations) << errors_text();
  }

  void assert_defined_function(const char* name_substr)
  {
    bool found = false;

    for(auto &fn : *llvm::unwrap(compile->module))
    {
      if(fn.getName().contains(name_substr) && !fn.isDeclaration())
      {
        found = true;
        break;
      }
    }

    ASSERT_TRUE(found) << "Expected defined function matching " << name_substr;
  }

  template<typename Pred>
  bool has_indirect_call_matching(const char* name_substr, Pred pred)
  {
    for(auto &fn : *llvm::unwrap(compile->module))
    {
      if(!fn.getName().contains(name_substr))
        continue;

      for(auto &bb : fn)
      {
        for(auto &inst : bb)
        {
          if(auto *call = llvm::dyn_cast<llvm::CallBase>(&inst))
          {
            if(call->isIndirectCall() && pred(call->getType()))
              return true;
          }
        }
      }
    }

    return false;
  }

  bool has_indirect_call_returning_i128(const char* name_substr)
  {
    return has_indirect_call_matching(name_substr,
      [](llvm::Type* ty) { return ty->isIntegerTy(128); });
  }

  bool has_indirect_call_returning_ptr(const char* name_substr)
  {
    return has_indirect_call_matching(name_substr,
      [](llvm::Type* ty) { return ty->isPointerTy(); });
  }

  bool has_indirect_call_returning_i128_ptr(const char* name_substr)
  {
    return has_indirect_call_matching(name_substr,
      [](llvm::Type* ty) {
        auto *st = llvm::dyn_cast<llvm::StructType>(ty);
        return (st != nullptr) && (st->getNumElements() == 2) &&
          st->getElementType(0)->isIntegerTy(128) &&
          st->getElementType(1)->isPointerTy();
      });
  }

  bool passes_fn_to_ext(const char* caller_substr,
    llvm::Function* expected_fn)
  {
    for(auto &fn : *llvm::unwrap(compile->module))
    {
      if(!fn.getName().contains(caller_substr))
        continue;

      for(auto &bb : fn)
      {
        for(auto &inst : bb)
        {
          if(auto *call = llvm::dyn_cast<llvm::CallBase>(&inst))
          {
            auto *callee = call->getCalledFunction();
            if((callee != nullptr) && (callee->getName() == "ext") &&
              (call->arg_size() == 1) &&
              (call->getArgOperand(0) == expected_fn))
              return true;
          }
        }
      }
    }

    return false;
  }
};

// Tests that need another result on a 32-bit target, or that need the same one
// though the program puts a number in an object. The parameter is the target
// triple. An empty one is the host.
class NoAllocTargetTest : public NoAllocLTOTest,
  public ::testing::WithParamInterface<std::string>
{
protected:
  void SetUp() override
  {
    NoAllocLTOTest::SetUp();

    if(GetParam().empty())
      return;

    codegen_pass_cleanup(&opt);
    std::string triple = GetParam();
    opt.triple = &triple[0];
    ASSERT_TRUE(codegen_pass_init(&opt));
  }
};

INSTANTIATE_TEST_SUITE_P(HostAndIlp32, NoAllocTargetTest,
  ::testing::Values("", "i686-unknown-linux-gnu"));


TEST_F(NoAllocLTOTest, NoAllocPureArithmeticPasses)
{
  const char* src =
    "class C\n"
    "  fun \\noalloc\\ fortytwo(): U32 => 42\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.fortytwo()";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocWithAllocationFails)
{
  const char* src =
    "class C\n"
    "  fun \\noalloc\\ make(): String =>\n"
    "    String\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.make()";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_TRUE(run_noalloc_check());
  ASSERT_TRUE(all_errors_report("a heap allocation")) << errors_text();
}

TEST_F(NoAllocLTOTest, KeepsCallsInUncheckedMethodsForLTO)
{
  // LTO decides about these calls. It has the optimized body of the function
  // then, and KeepNoAllocCalls needs to see them when ThinLTO imports `calls`.
  const char* src =
    "primitive P\n"
    "  fun \\noalloc\\ marked(n: U64): U64 => n * 3\n"
    "  fun \\noalloc, inline\\ always(n: U64): U64 => n * 5\n"
    "  fun unmarked(n: U64): U64 => n * 7\n"
    "  fun calls(n: U64): U64 => marked(n) + always(n) + unmarked(n)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.calls(3)";

  for(bool fat_lto : {false, true})
  {
    SCOPED_TRACE(fat_lto);
    TearDown();
    SetUp();
    opt.release = true;
    opt.fat_lto = fat_lto;
    TEST_COMPILE(src);
    ASSERT_TRUE(pony_specific_opt(compile));

    std::set<std::string> called;

    for(auto& fn : *llvm::unwrap(compile->module))
    {
      if(!fn.getName().contains("_calls_") || fn.isDeclaration())
        continue;

      for(auto& block : fn)
      {
        for(auto& inst : block)
        {
          auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);

          if((call == nullptr) || (call->getCalledFunction() == nullptr))
            continue;

          EXPECT_FALSE(call->isNoInline());
          llvm::StringRef name = call->getCalledFunction()->getName();

          for(const char* method : {"marked", "always", "unmarked"})
            if(name.contains(std::string("_") + method + "_"))
              called.insert(method);
        }
      }
    }

    EXPECT_EQ((std::set<std::string>{"always", "marked"}), called);
  }
}

TEST_F(NoAllocLTOTest, NoAllocCallingBareMethodPasses)
{
  const char* src =
    "primitive P\n"
    "  fun @add(a: U64, b: U64): U64 => a + b\n"
    "  fun \\noalloc\\ f(): U64 => P.add(1, 2)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f()";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocCallingAllocatingBareMethodFails)
{
  // The whole-program check follows a direct bare method call into its body.
  const char* src =
    "primitive P\n"
    "  fun @make(): String => String\n"
    "  fun \\noalloc\\ f(): String => P.make()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f()";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_TRUE(run_noalloc_check());
  ASSERT_TRUE(all_errors_report("a heap allocation")) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocForwardingMethodOfTwoTraitsFails)
{
  // C has one forwarding method for T1.f and T2.f, because the two take the
  // same types. It boxes the U128. Only the call in `two` can't allocate. That
  // must be reported whichever of the two ponyc finds first.
  const char* traits =
    "trait T1\n"
    "  fun ref f(n: U128): U64\n"
    "\n"
    "trait T2\n"
    "  fun \\noalloc\\ ref f(n: U128): U64\n"
    "\n"
    "class C is (T1 & T2)\n"
    "  var last: Any val = None\n"
    "  fun \\noalloc\\ ref f(n: Any val): U64 =>\n"
    "    last = n\n"
    "    1\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let n: U128 = 3\n";
  const char* calls =
    "\n"
    "  fun one(t: T1, n: U128): U64 => t.f(n)\n"
    "  fun \\noalloc\\ two(t: T2, n: U128): U64 => t.f(n)";

  for(const char* order : {"    one(C, n)\n    two(C, n)\n",
    "    two(C, n)\n    one(C, n)\n"})
  {
    SCOPED_TRACE(order);
    std::string src = std::string(traits) + order + calls;

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_report("a heap allocation")) << errors_text();
  }

  // Without the call in `two`, the allocation is allowed.
  std::string src = std::string(traits) + "    one(C, n)\n" + calls;
  TEST_COMPILE(src.c_str());
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocOfAnotherIntersectionMemberPasses)
{
  // OnlyT1 has no \noalloc\ in it or in T1. A call through (T3 & T1) gives T1 a
  // method with the types of T3.f, and OnlyT1 gets it from T1.
  const char* src =
    "trait T1\n"
    "  fun ref f(n: (U128 | None)): U64\n"
    "\n"
    "trait T3\n"
    "  fun \\noalloc\\ ref f(n: U128): U64\n"
    "\n"
    "class Both is (T1 & T3)\n"
    "  fun \\noalloc\\ ref f(n: (U128 | None)): U64 => 1\n"
    "\n"
    "class OnlyT1 is T1\n"
    "  var last: Any val = None\n"
    "  fun ref f(n: (U128 | None)): U64 =>\n"
    "    last = n\n"
    "    2\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let n: U128 = 3\n"
    "    isect(None, n)\n"
    "    later(n)\n"
    "\n"
    "  fun isect(x: ((T3 & T1) | None), n: U128) =>\n"
    "    match x\n"
    "    | let y: (T3 & T1) => y.f(n)\n"
    "    end\n"
    "\n"
    "  fun later(n: U128) =>\n"
    "    let t: T1 = OnlyT1\n"
    "    t.f(n)\n";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocOfAnotherMemberOnSharedMethodPasses)
{
  // D implements A and E, and only B.f is \noalloc\. A gets one method for
  // calls through (A & E) and (A & B), and D gets it from A. It boxes D's U128.
  const char* src =
    "trait A\n"
    "  fun ref f(x: U64): Any val\n"
    "\n"
    "trait B\n"
    "  fun \\noalloc\\ ref f(x: Any val): Any val\n"
    "\n"
    "trait E\n"
    "  fun ref f(x: Any val): Any val\n"
    "\n"
    "class C is (A & B)\n"
    "  fun \\noalloc\\ ref f(x: Any val): Any val => x\n"
    "\n"
    "class G is (A & E)\n"
    "  fun ref f(x: Any val): Any val => x\n"
    "\n"
    "class D is (A & E)\n"
    "  var n: U128 = 0\n"
    "  fun ref f(x: Any val): U128 => n = n + 1\n"
    "\n"
    "actor Main\n"
    "  var _e: (E | None) = None\n"
    "\n"
    "  new create(env: Env) =>\n"
    "    _e = D\n"
    "    let ab: (A & B) = C\n"
    "    ab.f(\"\")\n"
    "    let ae: (A & E) = G\n"
    "    ae.f(\"\")\n"
    "    go()\n"
    "\n"
    "  be go() =>\n"
    "    match _e\n"
    "    | let e: E => e.f(\"\")\n"
    "    end\n";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocCallThroughIntersectionFails)
{
  // T2.f is \noalloc\, but C's method for this call boxes the U128.
  const char* src =
    "trait T1\n"
    "  fun ref f(n: U128): U64\n"
    "\n"
    "trait T2\n"
    "  fun \\noalloc\\ ref f(n: U128): U64\n"
    "\n"
    "class C is (T1 & T2)\n"
    "  var last: Any val = None\n"
    "  fun \\noalloc\\ ref f(n: Any val): U64 =>\n"
    "    last = n\n"
    "    1\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    f(C, 3)\n"
    "\n"
    "  fun \\noalloc\\ f(x: (T1 & T2), n: U128): U64 => x.f(n)";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_TRUE(run_noalloc_check());
  ASSERT_TRUE(all_errors_report("a heap allocation")) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocBareCallTakesArgumentAsItsMethodDoes)
{
  // The call was checked against T's method, which takes a U128. Regardless of
  // member order, the call must keep U128 rather than widening to I's
  // (U128 | None), which would box the argument in the caller.
  std::string types =
    "trait T\n"
    "  fun \\noalloc\\ @m(a: U128): U128\n"
    "\n"
    "interface I\n"
    "  fun @m(a: (U128 | None)): (U128 | None)\n"
    "\n";

  // With this many types, the call goes through the vtable.
  for(const char* name : {"C", "D", "E", "F", "G"})
  {
    types += std::string("class ") + name + " is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | None)): U128 =>\n"
      "    match a | let n: U128 => n else 0 end\n"
      "\n";
  }

  for(const char* type : {"(T & I)", "(I & T)"})
  {
    SCOPED_TRACE(type);
    std::string src = types +
      "primitive P\n"
      "  fun \\noalloc\\ f[X: T ref](x: X, y: U128): U128 => x.m(y)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f[") + type + "](" + name + ", 1)\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_P(NoAllocTargetTest, NoAllocCallOfUnmarkedMethodWithBareCallOnIntersection)
{
  // g and the members' methods aren't \noalloc\, but f is, and it calls g.
  std::string types =
    "interface A\n"
    "  fun @m(t: (U8, U8), u: (U8 | None)): U32\n"
    "\n"
    "interface B\n"
    "  fun @m(t: (U8, U8), u: U8): U32\n"
    "\n";

  // With this many types, the call goes through the vtable.
  for(const char* name : {"C", "D", "E", "F", "G"})
  {
    types += std::string("class ") + name + "\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(t: (U8, U8), u: (U8 | None)): U32 => 1\n"
      "\n";
  }

  for(const char* type : {"(A & B)", "(B & A)"})
  {
    SCOPED_TRACE(type);
    std::string x(type);
    std::string src = types +
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + "): U32 => g[" + x + "](x)\n"
      "  fun g[X: B ref](x: X): U32 => x.m((1, 2), 3)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f(") + name + ")\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocBareCallWithOtherTupleType)
{
  // The call was checked against I's method. I's and T's methods take different
  // tuple types, but no value has to be boxed for either. With this many types,
  // the call goes through the vtable.
  for(const char* type : {"(T & I)", "(I & T)"})
  {
    SCOPED_TRACE(type);
    std::string x(type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: (U32, String)): U32\n"

      "trait I\n"
      "  fun @m(a: (U32, Array[U8] val)): U32\n"

      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", y: Array[U8] val): U32 =>\n"
      "    g[" + x + "](x, y)\n"
      "  fun g[X: I ref](x: X, y: Array[U8] val): U32 => x.m((1, y))\n";
    std::string main =
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let y: Array[U8] val = recover Array[U8] end\n";

    for(std::string n : {"1", "2", "3", "4", "5"})
    {
      src += "class C" + n + " is (T & I)\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U32, (String | Array[U8] val))): U32 => " +
        n + "\n";
      main += "    P.f(C" + n + ", y)\n";
    }

    src += main;
    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocBareCallBoxesResultInCaller)
{
  // The call was checked against I's method, but T's types fit it too. The
  // caller boxes the result, and that box doesn't have to be on the heap. A
  // method that returned the box would have to allocate it.
  for(const char* type : {"(T & I)", "(I & T)"})
  {
    SCOPED_TRACE(type);
    std::string x(type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U64): U64\n"

      "interface I\n"
      "  fun @m(a: U64): (U64 | None)\n"

      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U64): U64 => a\n"

      "class D is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U64): U64 => a + 1\n"

      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", a: U64): U64 => g[" + x + "](x, a)\n"
      "  fun g[X: I ref](x: X, a: U64): U64 =>\n"
      "    match x.m(a) | let n: U64 => n else 0 end\n"

      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C, 1)\n"
      "    P.f(D, 1)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_P(NoAllocTargetTest, NoAllocBareCallWithSmallNumberInTupleArgument)
{
  // The call was checked against I's method and passes a U8. An object's own
  // method takes a (U8 | None).
  for(const char* type : {"(T & I)", "(I & T)"})
  {
    SCOPED_TRACE(type);
    std::string x(type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: ((U8 | None), String)): U32\n"
      "\n"
      "trait I\n"
      "  fun @m(a: (U8, Array[U8] val)): U32\n"
      "\n"
      "class C is (T & I)\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: ((U8 | None), (String | Array[U8] val))): U32\n"
      "  =>\n"
      "    1\n"
      "\n"
      "class D is (T & I)\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: ((U8 | None), (String | Array[U8] val))): U32\n"
      "  =>\n"
      "    2\n"
      "\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", y: Array[U8] val): U32 =>\n"
      "    g[" + x + "](x, y)\n"
      "  fun g[X: I ref](x: X, y: Array[U8] val): U32 => x.m((1, y))\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let y: Array[U8] val = recover Array[U8] end\n"
      "    P.f(C, y)\n"
      "    P.f(D, y)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    // On 32-bit targets, the forwarding wrapper boxes the U8 argument inside
    // the tuple, and HeapToStack moves that box to the stack because C.m and
    // D.m do not capture it.
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocBareCallWithSmallNumberInTupleResult)
{
  // The call was checked against I's method and gets a (U8 | None). An object's
  // own method returns a U8. Only the objects' own methods are \noalloc\, which
  // is enough when there are few types that the object can have.
  for(const char* type : {"(T & I)", "(I & T)"})
  {
    SCOPED_TRACE(type);
    std::string x(type);
    std::string src =
      "interface val One\n"
      "  fun one(): U8\n"
      "\n"
      "interface val Two\n"
      "  fun two(): U8\n"
      "\n"
      "class val Both is (One & Two)\n"
      "  new val create() => None\n"
      "  fun one(): U8 => 1\n"
      "  fun two(): U8 => 2\n"
      "\n"
      "interface T\n"
      "  fun @m(a: Both): (U8, One)\n"
      "\n"
      "interface I\n"
      "  fun @m(a: Both): ((U8 | None), Two)\n"
      "\n"
      "class C\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: Both): (U8, Both) => (1, a)\n"
      "\n"
      "class D\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: Both): (U8, Both) => (2, a)\n"
      "\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", a: Both): U8 => g[" + x + "](x, a)\n"
      "  fun g[X: I ref](x: X, a: Both): U8 => x.m(a)._2.two()\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C, Both)\n"
      "    P.f(D, Both)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocBareCallAfterCallOnSubtype)
{
  // The call in `wide` is on a subtype of TI, and J's method isn't \noalloc\.
  // It comes first, so TI already has a method with the types of the call in
  // `f`, one that isn't \noalloc\.
  const char* src =
    "type TI is (T & I)\n"
    "\n"
    "trait T\n"
    "  fun \\noalloc\\ @m(a: (U32, String)): U32\n"
    "\n"
    "trait I\n"
    "  fun @m(a: (U32, Array[U8] val)): U32\n"
    "\n"
    "interface J\n"
    "  fun @m(a: (U32, Array[U16] val)): U32\n"
    "  fun @j() => None\n"
    "\n"
    "type Second is (String | Array[U8] val | Array[U16] val)\n"
    "\n"
    "class C is (T & I)\n"
    "  new create() => None\n"
    "  fun @j() => None\n"
    "  fun \\noalloc\\ @m(a: (U32, Second)): U32 => a._1\n"
    "\n"
    "class D is (T & I)\n"
    "  new create() => None\n"
    "  fun @j() => None\n"
    "  fun \\noalloc\\ @m(a: (U32, Second)): U32 => a._1\n"
    "\n"
    "primitive P\n"
    "  fun wide(x: (J & TI), y: Array[U8] val): U32 => g[(J & TI)](x, y)\n"
    "  fun \\noalloc\\ f(x: TI, y: Array[U8] val): U32 => g[TI](x, y)\n"
    "  fun g[X: I ref](x: X, y: Array[U8] val): U32 => x.m((1, y))\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: Array[U8] val = recover Array[U8] end\n"
    "    P.wide(C, y)\n"
    "    P.wide(D, y)\n"
    "    P.f(C, y)\n"
    "    P.f(D, y)";

  opt.release = true;
  TEST_COMPILE(src);
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_P(NoAllocTargetTest, NoAllocBareCallWithTypeArgumentOfOtherMember)
{
  // Only B's method can take K2, and only A's is \noalloc\. An object's own
  // method is a subtype of both. On 64-bit targets U8 -> (U8 | None) uses a
  // tagged pointer. On 32-bit targets, LTO moves the box in C's and D's
  // forwarding methods to the stack.
  for(const char* type : {"(A & B)", "(B & A)"})
  {
    SCOPED_TRACE(type);
    std::string x(type);
    std::string src =
      "trait val V1\n"
      "trait val V2\n"
      "\n"
      "primitive K2 is V2\n"
      "\n"
      "trait A\n"
      "  fun \\noalloc\\ @m[Z: V1](a: U8): U8\n"
      "\n"
      "trait B\n"
      "  fun @m[Z: V2](a: U8): U8\n"
      "\n"
      "class C is (A & B)\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m[Z: Any val](a: (U8 | None)): U8 =>\n"
      "    match a | let n: U8 => n else 0 end\n"
      "\n"
      "class D is (A & B)\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m[Z: Any val](a: (U8 | None)): U8 =>\n"
      "    match a | let n: U8 => n else 1 end\n"
      "\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + "): U8 => g[" + x + "](x)\n"
      "  fun g[X: B ref](x: X): U8 => x.m[K2](1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_P(NoAllocTargetTest, NoAllocBareCallOnUnionWithIntersection)
{
  // Every object has a \noalloc\ method, so the union can't use I's, which
  // isn't \noalloc\. Both intersection member orders must behave identically.
  for(const char* type : {"((N[U8] & I) | K)", "((I & N[U8]) | K)"})
  {
    SCOPED_TRACE(type);
    std::string src =
      "trait N[Z: Any val]\n"
      "  fun \\noalloc\\ @m(a: U8): (U8 | None)\n"
      "  fun \\noalloc\\ @m(a: U8): U8 iftype Z <: U8\n"
      "\n"
      "interface I\n"
      "  fun @m(a: U8): (U8 | None)\n"
      "  fun other() => None\n"
      "\n"
      "class C is N[U8]\n"
      "  new create() => None\n"
      "  fun other() => None\n"
      "  fun \\noalloc\\ @m(a: U8): U8 => a\n"
      "\n"
      "class D is N[U8]\n"
      "  new create() => None\n"
      "  fun other() => None\n"
      "  fun \\noalloc\\ @m(a: U8): U8 => a\n"
      "\n"
      "class K\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U8): (U8 | None) => a\n"
      "\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + std::string(type) + "): (U8 | None) =>\n"
      "    x.m(1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)\n"
      "    P.f(K)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    check_small_number_in_object();
  }
}

TEST_P(NoAllocTargetTest, NoAllocBareCallWithNumberForObject)
{
  // The call was checked against B's method, which takes a U32. An object's own
  // method takes a (Named | U32).
  for(const char* type : {"(A & B)", "(B & A)"})
  {
    SCOPED_TRACE(type);
    std::string x(type);
    std::string src =
      "interface Named\n"
      "  fun name(): String\n"
      "\n"
      "interface A\n"
      "  fun @m(a: Named): U32\n"
      "\n"
      "interface B\n"
      "  fun @m(a: U32): U32\n"
      "\n"
      "class C\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (Named | U32)): U32 =>\n"
      "    match a | let n: U32 => n else 0 end\n"
      "\n"
      "class D\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (Named | U32)): U32 =>\n"
      "    match a | let n: U32 => n else 1 end\n"
      "\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + "): U32 => g[" + x + "](x)\n"
      "  fun g[X: B ref](x: X): U32 => x.m(7)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_P(NoAllocTargetTest,
  NoAllocMethodOfIntersectionMemberThatObjectDoesNotHave)
{
  // The call uses the types of I's method. E satisfies I and can get a method
  // for that call, but it doesn't implement T. So E's method can allocate.
  for(std::string type : {"(T & I)", "(I & T)"})
  {
    SCOPED_TRACE(type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: (U32, Any val)): (U32, (U32 | None))\n"
      "\n"
      "interface I\n"
      "  fun @m(a: (U32, String)): (U32, (U32 | String))\n"
      "\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U32, Any val)): (U32, U32) => (a._1, a._1)\n"
      "\n"
      "class E\n"
      "  new create() => None\n"
      "  fun @m(a: (U32, Any val)): (U32, (U32 | String)) => (a._1, String)\n"
      "\n"
      "primitive P\n"
      "  fun f(x: " + type + "): (U32 | String) =>\n"
      "    g[" + type + "](x)\n"
      "  fun g[X: I ref](x: X): (U32 | String) => x.m((1, \"a\"))._2\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.g[I](E)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_P(NoAllocTargetTest, NoAllocMethodOfIntersectionMemberCalledWithOtherTypes)
{
  // C's method doesn't allocate, but converting an argument to its parameter
  // type can. No \noalloc\ method makes that conversion.
  for(const char* fun : {"@m", "m"})
  {
    for(const char* type : {"(T & I)", "(I & T)"})
    {
      std::string name(fun);
      SCOPED_TRACE(name + " " + type);
      std::string src =
        "trait T\n"
        "  fun \\noalloc\\ " + name + "(a: (U8, U8)): Any val\n"
        "\n"
        "interface I\n"
        "  fun " + name + "(a: (U64, U8)): Any val\n"
        "\n"
        "class C is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ " + name + "(a: (Any val, U8)): Any val =>\n"
        "    a._1\n"
        "\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    f(C)\n"
        "    g[" + type + "](C)\n"
        "\n"
        "  fun f(x: " + type + "): Any val => x.m((U8(3), U8(4)))\n"
        "  fun g[X: I ref](x: X): Any val => x.m((3, 4))";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }
  }
}

TEST_F(NoAllocLTOTest, NoAllocBareCallWithTypesOfOtherIntersectionMember)
{
  // The U128 result has to be boxed for the caller's own result. That is an
  // error only in a \noalloc\ caller.
  const char* types =
    "trait T\n"
    "  fun \\noalloc\\ @m(a: U8): U128\n"
    "\n"
    "interface I\n"
    "  fun @m(a: (U8 | None)): Any val\n"
    "\n"
    "class C is T\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ @m(a: (U8 | None)): U128 => 1\n"
    "\n"
    "class D is T\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ @m(a: (U8 | None)): U128 => 2\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(C)\n"
    "    P.f(D)\n"
    "\n"
    "primitive P\n";

  for(const char* type : {"(T & I)", "(I & T)"})
  {
    SCOPED_TRACE(type);
    std::string x(type);
    std::string good = std::string(types) +
      "  fun f(x: " + x + "): Any val => g[" + x + "](x)\n"
      "  fun g[X: I ref](x: X): Any val => x.m(1)";

    opt.release = true;
    TEST_COMPILE(good.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* type : {"(T & I)", "(I & T)"})
  {
    SCOPED_TRACE(std::string("bad ") + type);
    std::string bad = std::string(types) +
      "  fun \\noalloc\\ f(x: " + type + "): Any val => x.m(1)";

    opt.release = true;
    TEST_COMPILE(bad.c_str());
    EXPECT_TRUE(run_noalloc_check());
    // Both orders use a U128 result, so f boxes it on all targets.
    EXPECT_TRUE(all_errors_report("a heap allocation")) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocCallThroughIntersectionPassingObjectsPasses)
{
  // The method of (T & I) has the types of both members' methods. C's and D's
  // own methods take the tuple as it is.
  for(const char* type : {"(T & I)", "(I & T)"})
  {
    SCOPED_TRACE(type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ m(a: (U32, String)): U32\n"
      "\n"
      "interface I\n"
      "  fun m(a: (U32, (String | None))): U32\n"
      "\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: (U32, (String | None | Main))): U32 => a._1\n"
      "\n"
      "class D is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: (U32, (String | None | Main))): U32 => a._1\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    f(C)\n"
      "    f(D)\n"
      "\n"
      "  fun \\noalloc\\ f(x: " + std::string(type) + "): U32 =>\n"
      "    x.m((1, \"a\"))";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocCallOnConstraintThatRulesOutTypesPasses)
{
  // A is a Fast, whose method doesn't allocate.
  for(const char* slow : {"class Slow\n  fun tag name(): U32 => 1\n",
    "actor Slow\n  be name() => None\n"})
  {
    SCOPED_TRACE(slow);
    std::string src = std::string(slow) +
      "\n"
      "class Slower\n"
      "  fun tag name(): U32 => 2\n"
      "\n"
      "class Fast\n"
      "  new tag create() => None\n"
      "  fun \\noalloc\\ tag name(): U32 => 3\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    f[Fast tag](Fast)\n"
      "\n"
      "  fun \\noalloc\\ f[\n"
      "    A: ((Slow tag | Fast tag) & (Slower tag | Fast tag))](a: A): U32\n"
      "  =>\n"
      "    a.name()\n"
      "    4";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocCallOnConstraintThatLeavesTrait)
{
  // Every A is a FastTrait. An actor can implement its function with a
  // behaviour. Then the call sends a message, and only this check can tell.
  struct { const char* fast; const char* result; bool fails; } cases[] =
  {
    {"class Fast is FastTrait\n"
      "  new tag create() => None\n"
      "  fun \\noalloc\\ tag name(): U32 => 1\n", "U32", false},
    {"actor Fast is FastTrait\n"
      "  new create() => None\n"
      "  be \\noalloc\\ name() => None\n", "None", true}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.fast);
    TearDown();
    SetUp();

    std::string src = std::string(c.fast) +
      "\n"
      "trait tag FastTrait\n"
      "  fun \\noalloc\\ tag name(): " + c.result + "\n"
      "\n"
      "class Slow\n"
      "  fun tag name(): U32 => 2\n"
      "\n"
      "class Slower\n"
      "  fun tag name(): U32 => 3\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    f[Fast tag](Fast)\n"
      "\n"
      "  fun \\noalloc\\ f[\n"
      "    A: ((FastTrait | Slow tag) & (FastTrait | Slower tag))](a: A): U32\n"
      "  =>\n"
      "    a.name()\n"
      "    4";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_EQ(c.fails, run_noalloc_check()) << errors_text();

    if(c.fails)
      EXPECT_NE(std::string::npos, errors_text().find("message"))
        << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocCallThroughIntersectionTakingNumberOutOfBox)
{
  // The method that the intersection gives D takes the number out of a box for
  // D's own method. That doesn't allocate.
  const char* src =
    "trait T\n"
    "  fun \\noalloc\\ m(a: U128): U32\n"
    "\n"
    "interface I\n"
    "  fun m(a: (U128 | None)): U32\n"
    "\n"
    "class C is T\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ m(a: (U128 | None)): U32 => 1\n"
    "\n"
    "class C2 is T\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ m(a: (U128 | None)): U32 => 2\n"
    "\n"
    "class C3 is T\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ m(a: (U128 | None)): U32 => 3\n"
    "\n"
    "class C4 is T\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ m(a: (U128 | None)): U32 => 4\n"
    "\n"
    "class C5 is T\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ m(a: (U128 | None)): U32 => 5\n"
    "\n"
    "class D is T\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ m(a: U128): U32 => 6\n"
    "\n"
    "primitive P\n"
    "  fun \\noalloc\\ f(x: (I & T), a: (U128 | None)): U32 => x.m(a)\n"
    "  fun g(x: T, a: U128): U32 => x.m(a)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(C, None)\n"
    "    P.f(C2, None)\n"
    "    P.f(C3, None)\n"
    "    P.f(C4, None)\n"
    "    P.f(C5, None)\n"
    "    P.g(D, 1)";

  opt.release = true;
  TEST_COMPILE(src);
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}

#ifndef PLATFORM_IS_ILP32
TEST_F(NoAllocLTOTest, NoAllocCallThroughIntersectionWithNumberInPointer)
{
  // The classes keep the number as an object. These numbers fit in the pointer,
  // so that needs no box. On a 32-bit target, none does.
  std::vector<std::string> types = {"Bool", "U8", "I8", "U16", "I16", "U32",
    "I32", "F32"};

  if(target_is_llp64(opt.triple))
  {
    types.push_back("ULong");
    types.push_back("ILong");
  }

  for(const std::string& type : types)
  {
    SCOPED_TRACE(type);
    std::string value = (type == "Bool") ? "true" : "1";
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ ref m(a: " + type + ", b: U32): U32\n"
      "\n"
      "interface I\n"
      "  fun ref m(a: " + type + ", b: (U32 | None)): U32\n"
      "\n";
    std::string calls;

    // With this many types, the call goes through the vtable.
    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is T\n"
        "  var last: Any val = None\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ ref m(a: Any val, b: (U32 | None)): U32 =>\n"
        "    last = a\n"
        "    1\n"
        "\n";
      calls += std::string("    P.f(") + name + ", " + value + ")\n";
    }

    src +=
      "primitive P\n"
      "  fun \\noalloc\\ f(x: (T & I), n: " + type + "): U32 =>\n"
      "    x.m(n, 2)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + calls;

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}
#endif

TEST_F(NoAllocLTOTest, NoAllocBehaviourCalledThroughInterfaceWithOtherTypes)
{
  // \noalloc\ covers what A does with the message. The method that I gives A
  // sends the message, and that allocates.
  const char* src =
    "interface tag I\n"
    "  fun tag m(a: U32): None\n"
    "\n"
    "actor A\n"
    "  var x: U32 = 0\n"
    "  new create() => None\n"
    "  be \\noalloc\\ m(a: (U32 | None)) => x = 1\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    f(A)\n"
    "\n"
    "  fun f(x: I) => x.m(1)";

  opt.release = true;
  TEST_COMPILE(src);
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocActorConstructorCalledThroughIntersection)
{
  // \noalloc\ covers what A does with the message. The call in g has an
  // intersection as its receiver, and one member has a constructor. No object
  // has that type, so the call never runs A's constructor.
  const char* src =
    "interface tag I\n"
    "  new tag m(a: (U32 | None))\n"
    "\n"
    "interface tag J\n"
    "  fun tag m(a: U32): Any tag\n"
    "\n"
    "actor A is I\n"
    "  let x: U32\n"
    "  new \\noalloc\\ m(a: (U32 | None)) => x = 1\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    k(A.m(1))\n"
    "    f(None)\n"
    "\n"
    "  fun k(i: I) => None\n"
    "\n"
    "  fun f(x: ((J & I) | None)) =>\n"
    "    match x\n"
    "    | let y: (J & I) => g[(J & I)](y)\n"
    "    end\n"
    "\n"
    "  fun g[X: J](x: X) => x.m(1)";

  opt.release = true;
  TEST_COMPILE(src);
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}

#ifndef PLATFORM_IS_ILP32
TEST_F(NoAllocLTOTest, NoAllocClassConstructorCalledThroughIntersection)
{
  // The call in h has an intersection as its receiver, and one member has a
  // constructor. No object has that type, so K gets no method for the call in
  // g that isn't \noalloc\. This needs a U32 that isn't boxed, so not a 32-bit
  // target.
  const char* src =
    "interface ref I\n"
    "  new ref m(a: U32)\n"
    "\n"
    "interface ref J\n"
    "  fun ref m(a: U32): Any ref\n"
    "\n"
    "class K is I\n"
    "  let x: U32\n"
    "  new \\noalloc\\ ref m(a: (U32 | None)) => x = 1\n"
    "\n"
    "class D\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ ref m(a: U32): Any ref => this\n"
    "\n"
    "class E\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ ref m(a: U32): Any ref => this\n"
    "\n"
    "class F\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ ref m(a: U32): Any ref => this\n"
    "\n"
    "class G\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ ref m(a: U32): Any ref => this\n"
    "\n"
    "class H\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ ref m(a: U32): Any ref => this\n"
    "\n"
    "primitive P\n"
    "  fun k(i: I) => None\n"
    "  fun \\noalloc\\ f(x: J): Bool => g(x)\n"
    "  fun g(x: J): Bool => x.m(1); true\n"
    "  fun both(x: ((J & I) | None)) =>\n"
    "    match x\n"
    "    | let y: (J & I) => h[(J & I)](y)\n"
    "    end\n"
    "  fun h[X: J](x: X) => x.m(1)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.k(K.m(1))\n"
    "    P.f(D)\n"
    "    P.f(E)\n"
    "    P.f(F)\n"
    "    P.f(G)\n"
    "    P.f(H)\n"
    "    P.both(None)";

  opt.release = true;
  TEST_COMPILE(src);
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}
#endif

TEST_F(NoAllocLTOTest, NoAllocOfBareMethodWithOtherParameterCount)
{
  // The call in g has the parameters of I's method. C's method takes one less,
  // so C isn't an (I & T), and the call can't run it.
  const char* src =
    "trait T\n"
    "  fun \\noalloc\\ @m(a: U32): U32\n"
    "\n"
    "interface I\n"
    "  fun @m(a: U32, b: U32): U32\n"
    "\n"
    "class C is T\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ @m(a: U32): U32 => a\n"
    "\n"
    "class D is I\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ @m(a: U32, b: U32): U32 => b\n"
    "\n"
    "primitive P\n"
    "  fun \\noalloc\\ t(x: T): U32 => x.m(1)\n"
    "  fun i(x: I): U32 => x.m(1, 2)\n"
    "  fun both(x: ((I & T) | None)) =>\n"
    "    match x\n"
    "    | let y: (I & T) => g[(I & T)](y)\n"
    "    end\n"
    "  fun g[X: I ref](x: X): U32 => x.m(1, 2)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.t(C)\n"
    "    P.i(D)\n"
    "    P.both(None)";

  opt.release = true;
  TEST_COMPILE(src);
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocMethodCalledThroughOtherTraitCanBeBoxed)
{
  // C's own method is \noalloc\, but calling it with T's types can make a box
  // for the number. T's method isn't \noalloc\, so a call through T can
  // allocate.
  for(const char* name : {"Bool", "U8", "I8", "U16", "I16", "U32", "I32", "U64",
    "I64", "U128", "I128", "ULong", "ILong", "USize", "ISize", "F32", "F64"})
  {
    SCOPED_TRACE(name);
    std::string type(name);
    std::string value = (type == "Bool") ? "true" : "3";
    std::string src =
      "trait T\n"
      "  fun ref f(n: " + type + "): U64\n"
      "\n"
      "class C is T\n"
      "  var last: Any val = None\n"
      "  fun \\noalloc\\ ref f(n: Any val): U64 =>\n"
      "    last = n\n"
      "    1\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    f(C, " + value + ")\n"
      "\n"
      "  fun f(x: T, n: " + type + "): U64 => x.f(n)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

#ifndef PLATFORM_IS_ILP32
TEST_F(NoAllocLTOTest, NoAllocCallOnUnionWithCombinedMethodPasses)
{
  // Neither A's nor B's method covers the other one, so the method of (A | B)
  // combines them. A 32-bit target boxes the U8.
  const char* src =
    "trait T\n"
    "  fun \\noalloc\\ m(a: U8): (U8 | None | Bool)\n"
    "\n"
    "class A is T\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ m(a: (U8 | None)): (U8 | None) => a\n"
    "\n"
    "class B is T\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ m(a: (U8 | Bool)): (U8 | Bool) => a\n"
    "\n"
    "primitive P\n"
    "  fun \\noalloc\\ f[X: T box](x: X): (U8 | None | Bool) => x.m(7)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[(A box | B box)](A)\n"
    "    P.f[(A box | B box)](B)";

  opt.release = true;
  TEST_COMPILE(src);
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}
#endif

TEST_F(NoAllocLTOTest, NoAllocOfBareMethodNotForTypeWithoutTrait)
{
  // NotT doesn't implement T. It gets the method that a call on the
  // intersection adds to I, and that method boxes NotT's U128.
  for(const char* type : {"(T & I)", "(I & T)"})
  {
    SCOPED_TRACE(type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U32): (String | U128)\n"
      "\n"
      "interface I\n"
      "  fun @m(a: U32): (String | U128 | None)\n"
      "\n"
      "class IsT is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U32): String => \"a\"\n"
      "\n"
      "class NotT\n"
      "  new create() => None\n"
      "  fun @m(a: U32): U128 => 1\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    on_i(NotT)\n"
      "    on_both(IsT)\n"
      "\n"
      "  fun on_i(x: I): Bool => x.m(1) is None\n"
      "  fun on_both(x: " + std::string(type) + "): Bool => x.m(1) is None";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

#ifndef PLATFORM_IS_ILP32
TEST_F(NoAllocLTOTest, NoAllocOfBareMethodForTypeWithNoAllocMethod)
{
  // (I & T) picks T's \noalloc\ bare method even with I before T, whether or
  // not a separate call on (U & T) is present. C to G do not inherit U's
  // \noalloc\ method from (U & T).
  for(const char* type : {"(I & T)", "(T & I)"})
  {
    for(bool call_g : {true, false})
    {
      SCOPED_TRACE(std::string(type) + (call_g ? " with g" : " without g"));
      std::string types =
        "trait T\n"
        "  fun \\noalloc\\ @m(a: U128, b: U32): U32\n"
        "\n"
        "trait U\n"
        "  fun \\noalloc\\ @m(a: U128, b: (U32 | None)): U32\n"
        "\n"
        "interface I\n"
        "  fun @m(a: U128, b: (U32 | None)): U32\n"
        "\n"
        "class H is (T & U)\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None), b: (U32 | None)): U32 => 2\n"
        "\n";
      std::string calls = std::string(call_g ? "    g(H, 1)\n" : "") +
        "    f(H, 1)\n";

      // With this many types, the call goes through the vtable.
      for(const char* name : {"C", "D", "E", "F", "G"})
      {
        types += std::string("class ") + name + " is T\n"
          "  new create() => None\n"
          "  fun \\noalloc\\ @m(a: (U128 | None), b: (U32 | None)): U32 =>\n"
          "    match a | let n: U128 => 1 else 0 end\n"
          "\n";
        calls += std::string("    f(") + name + ", 1)\n";
      }

      std::string src = types +
        "actor Main\n"
        "  new create(env: Env) =>\n" + calls +
        "\n"
        "  fun \\noalloc\\ f(x: " + std::string(type) + ", n: U128): U32 =>\n"
        "    x.m(n, 2)\n"
        "  fun \\noalloc\\ g(x: (U & T), n: U128): U32 => x.m(n, 2)";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }
  }
}
#endif

TEST_F(NoAllocLTOTest, NoAllocOfBareMethodOutsideTheIntersection)
{
  // N isn't a J (N.@m takes (U32, U32) rather than U8), so N is not a
  // possible target of the call in g. N isn't a (T & I) either, so it gets no
  // method for that U8 signature.
  const char* src =
    "trait T\n"
    "  fun \\noalloc\\ @m(a: U8): (String | U128)\n"
    "\n"
    "interface I\n"
    "  fun @m(a: (U32, U32)): (String | U128 | None)\n"
    "\n"
    "interface J\n"
    "  fun @m(a: U8): (String | U128)\n"
    "\n"
    "class C is T\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ @m(a: (U8 | (U32, U32))): String => \"a\"\n"
    "\n"
    "class D is T\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ @m(a: (U8 | (U32, U32))): String => \"b\"\n"
    "\n"
    "class N\n"
    "  new create() => None\n"
    "  fun @m(a: (U32, U32)): U128 => 1\n"
    "\n"
    "primitive P\n"
    "  fun \\noalloc\\ f(x: T, n: U8): Bool => g(x, 1)\n"
    "  fun g(x: J, n: U8): Bool => x.m(n); true\n"
    "  fun both(x: (T & I), n: U8): Bool => x.m(n); true\n"
    "  fun i(x: I, n: U32): Bool => x.m((n, n)); true\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(C, 1)\n"
    "    P.f(D, 1)\n"
    "    P.both(C, 1)\n"
    "    P.i(N, 1)\n";

  opt.release = true;
  TEST_COMPILE(src);
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocOfBareMethodInTupleNotForTypeWithoutTrait)
{
  // The method that the intersection gives N takes the first element out of an
  // object and boxes the second. No \noalloc\ method calls it.
  const char* src =
    "trait T\n"
    "  fun \\noalloc\\ @m(x: Pair): ((U32, Any val), (String | U128))\n"
    "\n"
    "interface I\n"
    "  fun @m(x: Pair): ((U32, Any val), (String | U128 | None))\n"
    "\n"
    "class Pair\n"
    "  let p: ((U32, String) | (U32, C val))\n"
    "  new create() => p = (7, \"a\")\n"
    "\n"
    "class C is T\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ @m(x: Pair): ((U32, Any val), String) =>\n"
    "    ((1, \"a\"), \"b\")\n"
    "\n"
    "class N\n"
    "  new create() => None\n"
    "  fun @m(x: Pair): (((U32, String) | (U32, C val)), U128) =>\n"
    "    (x.p, 5)\n"
    "\n"
    "primitive P\n"
    "  fun i(x: I, p: Pair) => x.m(p)\n"
    "  fun both(x: (T & I), p: Pair) => x.m(p)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.i(N, Pair)\n"
    "    P.both(C, Pair)";

  opt.release = true;
  TEST_COMPILE(src);
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocBareMethodOfTraitThatBoxesResultFails)
{
  // C implements the \noalloc\ method, and the call through T boxes its result.
  const char* src =
    "trait T\n"
    "  fun \\noalloc\\ @m(a: U32): (String | U128)\n"
    "\n"
    "class C is T\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ @m(a: U32): U128 => 1\n"
    "\n"
    "primitive P\n"
    "  fun \\noalloc\\ f(x: T): (String | U128) => x.m(1)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(C)";

  opt.release = true;
  TEST_COMPILE(src);
  EXPECT_TRUE(run_noalloc_check());
  EXPECT_TRUE(all_errors_report("a heap allocation")) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocOfBareMethodForTypeThatReturnsAnObject)
{
  // f can call N's method. It isn't \noalloc\, but it doesn't allocate. An
  // unrelated call on (T & I) doesn't change that (ponylang/ponyc#8695).
  for(bool with_both : {true, false})
  {
    SCOPED_TRACE(with_both ? "with both" : "without both");
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(x: C): (U32, Any val)\n"
      "\n"
      "interface I\n"
      "  fun @m(x: C): (U32, Any val)\n"
      "\n"
      "class C is T\n"
      "  let _x: ((U32, String) | (U32, Env))\n"
      "  new create() => _x = (7, \"seven\")\n"
      "  fun ref get(): ((U32, String) | (U32, Env)) => _x\n"
      "  fun \\noalloc\\ @m(x: C): ((U32, String) | (U32, Env)) => x.get()\n"
      "\n"
      "class N\n"
      "  new create() => None\n"
      "  fun @m(x: C): ((U32, String) | (U32, Env)) => x.get()\n"
      "\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: I, c: C): U32 => g(x, c)\n"
      "  fun g(x: I, c: C): U32 => x.m(c)._1\n"
      "  fun both(x: (T & I), c: C): U32 => x.m(c)._1\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C, C)\n"
      "    P.f(N, C)\n" +
      std::string(with_both ? "    P.both(C, C)\n" : "");

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

#ifndef PLATFORM_IS_ILP32
TEST_F(NoAllocLTOTest, NoAllocOfBareMethodThatReturnsNumberInPointer)
{
  // f can call N's method. It isn't \noalloc\, but it doesn't allocate. An
  // unrelated call on (T & I) doesn't change that (ponylang/ponyc#8695).
  for(bool with_both : {true, false})
  {
    SCOPED_TRACE(with_both ? "with both" : "without both");
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U32): (U32 | None)\n"
      "\n"
      "interface I\n"
      "  fun @m(a: U32): (U32 | None)\n"
      "\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U32): U32 => a\n"
      "\n"
      "class N\n"
      "  new create() => None\n"
      "  fun @m(a: U32): U32 => a\n"
      "\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: I): (U32 | None) => g(x)\n"
      "  fun g(x: I): (U32 | None) => x.m(1)\n"
      "  fun both(x: (T & I)): (U32 | None) => x.m(1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(N)\n" +
      std::string(with_both ? "    P.both(C)" : "");

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocOfBareMethodForOtherTypeArguments)
{
  // N implements T[String], whose @m is not \noalloc\. Because N cannot have
  // type T[U8], it is not a possible target of the call in f. C returns U32
  // into (U32 | None), which only fits in a pointer on 64-bit targets.
  const char* src =
    "trait T[A: Any val]\n"
    "  fun @m(a: U32): (U32 | None)\n"
    "  fun \\noalloc\\ @m(a: U32): (U32 | None) iftype A <: U8\n"
    "\n"
    "interface I\n"
    "  fun @m(a: U32): (U32 | None)\n"
    "\n"
    "class C is T[U8]\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ @m(a: U32): U32 => a\n"
    "\n"
    "class N is T[String]\n"
    "  new create() => None\n"
    "  fun @m(a: U32): U32 => a\n"
    "\n"
    "primitive P\n"
    "  fun \\noalloc\\ f(x: (T[U8] & I)): (U32 | None) => x.m(1)\n"
    "  fun g(x: I): (U32 | None) => x.m(1)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(C)\n"
    "    P.g(N)";

  opt.release = true;
  TEST_COMPILE(src);
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}
#endif

TEST_F(NoAllocLTOTest, NoAllocOfBareMethodThatReturnsObject)
{
  // f can call N's method. It isn't \noalloc\, but it doesn't allocate. An
  // unrelated call on (T & I) doesn't change that (ponylang/ponyc#8695).
  for(bool with_both : {true, false})
  {
    SCOPED_TRACE(with_both ? "with both" : "without both");
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U32): (String | U128)\n"
      "\n"
      "interface I\n"
      "  fun @m(a: U32): (String | U128 | None)\n"
      "\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U32 | None)): String => \"a\"\n"
      "\n"
      "class N\n"
      "  new create() => None\n"
      "  fun @m(a: (U32 | None)): String => \"b\"\n"
      "\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: I): Bool => g(x); true\n"
      "  fun g(x: I): (String | U128 | None) => x.m(1)\n"
      "  fun both(x: (T & I)): (String | U128 | None) => x.m(1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(N)\n" +
      std::string(with_both ? "    P.both(C)" : "");

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocBareCallOfSpecializedTraitMethodPasses)
{
  // The type arguments of the trait choose between two methods, and both are
  // \noalloc\.
  const char* src =
    "trait T[A: Any val]\n"
    "  fun \\noalloc\\ @m(a: U32): U32\n"
    "  fun \\noalloc\\ @m(a: U32): U32 iftype A <: U8\n"
    "\n"
    "trait T2\n"
    "  fun z(): U32 => 1\n"
    "\n"
    "class C is (T[U8] & T2)\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ @m(a: U32): U32 => a\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    f(C, 3)\n"
    "\n"
    "  fun \\noalloc\\ f(x: (T[U8] & T2), n: U32): U32 => x.m(n)";

  opt.release = true;
  TEST_COMPILE(src);
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocMethodWithBoxedTupleResultPasses)
{
  // C's method returns a tuple in an object. Taking T's result out of it can't
  // allocate. Taking I's can: the code for that handles every tuple type in the
  // program, and the U128 in the tuple that `other` holds needs a box.
  const char* src =
    "trait T\n"
    "  fun \\noalloc\\ m(): (U32, Any val)\n"
    "\n"
    "interface I\n"
    "  fun m(): ((U32 | None), Any val)\n"
    "\n"
    "class C is T\n"
    "  let _x: ((U32, String) | (U32, Env))\n"
    "  new create() => _x = (7, \"seven\")\n"
    "  fun \\noalloc\\ m(): ((U32, String) | (U32, Env)) => _x\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let other: Any val = (U128(3), \"x\")\n"
    "    let c = C\n"
    "    t(c)\n"
    "    i(c)\n"
    "\n"
    "  fun t(x: T): U32 => x.m()._1\n"
    "  fun i(x: I): (U32 | None) => x.m()._1";

  opt.release = true;
  TEST_COMPILE(src);
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocBareCallWithTypeArgumentThatTraitRejects)
{
  // K2 does not meet A's constraint, and B's method is not \noalloc\. But the
  // optimizer removes the box that C and D make for the argument, so nothing
  // that the call can run allocates.
  for(const char* type : {"(A & B)", "(B & A)"})
  {
    SCOPED_TRACE(type);
    std::string x(type);
    std::string types =
      "trait val V1\n"
      "\n"
      "trait val V2\n"
      "\n"
      "primitive K2 is V2\n"
      "\n"
      "trait A\n"
      "  fun \\noalloc\\ @m[Z: V1](a: U128): U32\n"
      "\n"
      "trait B\n"
      "  fun @m[Z: V2](a: U128): U32\n"
      "\n";
    std::string calls;

    // With this many types, the call goes through the vtable.
    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      types += std::string("class ") + name + " is (A & B)\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m[Z: Any val](a: (U128 | None)): U32 =>\n"
        "    match a | let n: U128 => 1 else 0 end\n"
        "\n";
      calls += std::string("    P.f(") + name + ", 1)\n";
    }

    std::string src = types +
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", n: U128): U32 => g[" + x + "](x, n)\n"
      "  fun g[X: B ref](x: X, n: U128): U32 => x.m[K2](n)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + calls;

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

#ifndef PLATFORM_IS_ILP32
TEST_F(NoAllocLTOTest, NoAllocOfTypesFoundInAnyOrder)
{
  // The method for the call boxes the U128 like the one that has the trait's
  // types, which is \noalloc\. The compiler finds D before or after the call on
  // C, depending on the order in create. A hash of the names gives the order in
  // which D gets methods from the trait and from the intersection, so try
  // several names. This needs a U32 that isn't boxed, so not a 32-bit target.
  for(const char* name : {"Ta", "Tb", "Tc", "Td", "Te", "Tf", "Tg", "Th"})
  {
    std::string trait(name);

    std::string type = "(" + trait + " & I)";
    SCOPED_TRACE(type);
    std::string types =
      "interface Named\n"
      "  fun name(): String\n"
      "\n"
      "class val Bob\n"
      "  new val create() => None\n"
      "  fun name(): String => \"bob\"\n"
      "\n"
      "trait " + trait + "\n"
      "  fun \\noalloc\\ @m(a: U128, b: U32): U32\n"
      "\n"
      "interface I\n"
      "  fun @m(a: U128, b: Named val): U32\n"
      "\n";

    for(const char* c : {"C", "D"})
    {
      types += std::string("class ") + c + " is " + trait + "\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None), b: (Named val | U32))\n"
        "    : U32\n"
        "  =>\n"
        "    match a | let n: U128 => 1 else 0 end\n"
        "\n";
    }

    types +=
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + type + ", b: Named val): U32 =>\n"
      "    g[" + type + "](x, b)\n"
      "  fun g[X: I ref](x: X, b: Named val): U32 => x.m(3, b)\n"
      "\n"
      "actor Main\n"
      "  fun later() => P.f(D, Bob)\n"
      "\n"
      "  new create(env: Env) =>\n";

    for(const char* calls : {"    later()\n    P.f(C, Bob)",
      "    P.f(C, Bob)\n    later()"})
    {
      SCOPED_TRACE(calls);
      std::string src = types + calls;

      opt.release = true;
      TEST_COMPILE(src.c_str());
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }
  }
}
#endif

TEST_F(NoAllocLTOTest, NoAllocMatchingUnannotatedBodyFails)
{
  // A.make and Z.make have the same body, and only Z.make is \noalloc\.
  // The allocation in Z.make must still be reported when ponyc merges
  // identical functions. MergeFunctions keeps the body of the function whose
  // name sorts first, so the unannotated class must sort before the annotated
  // one for this test to cover a \noalloc\ function merging into an
  // unannotated one.
  const char* src =
    "class A\n"
    "  fun make(): String =>\n"
    "    String\n"
    "\n"
    "class Z\n"
    "  fun \\noalloc\\ make(): String =>\n"
    "    String\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    A.make()\n"
    "    Z.make()";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_TRUE(run_noalloc_check());
  ASSERT_TRUE(all_errors_report("a heap allocation")) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocCallingAllocatingNoAllocReportsCalleeOnly)
{
  // A \noalloc\ caller trusts a \noalloc\ callee, so the callee's allocation
  // is reported once, against the callee. If LTO inlines the callee, the caller
  // has the allocation too.
  const char* src =
    "class C\n"
    "  fun \\noalloc, noinline\\ make(): String =>\n"
    "    String\n"
    "\n"
    "  fun \\noalloc\\ wrap(): String =>\n"
    "    make()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.wrap()";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_TRUE(run_noalloc_check());
  ASSERT_EQ(1u, errors.size());
  ASSERT_TRUE(all_errors_report("a heap allocation")) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocTransitiveAllocationFails)
{
  const char* src =
    "class Helper\n"
    "  fun allocates(): String => String\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ go(h: Helper): String =>\n"
    "    h.allocates()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.go(Helper)";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_TRUE(run_noalloc_check());
  ASSERT_TRUE(all_errors_report("a heap allocation")) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocCallingNoAllocPasses)
{
  const char* src =
    "class Helper\n"
    "  fun \\noalloc\\ pure(): U32 => 42\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ go(h: Helper): U32 =>\n"
    "    h.pure()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.go(Helper)";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocBePureBodyPasses)
{
  const char* src =
    "actor A\n"
    "  var _x: U32 = 0\n"
    "  be \\noalloc\\ bump(v: U32) =>\n"
    "    _x = v\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    A.bump(1)";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocTransitiveFFICallFails)
{
  const char* src =
    "use @pony_os_errno[I32]()\n"
    "\n"
    "class Helper\n"
    "  fun get_errno(): I32 =>\n"
    "    @pony_os_errno()\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ go(h: Helper): I32 =>\n"
    "    h.get_errno()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.go(Helper)";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_TRUE(run_noalloc_check());
  ASSERT_TRUE(all_errors_report("an FFI call")) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocTransitiveBareLambdaCallFails)
{
  const char* src =
    "class Helper\n"
    "  fun call_bare(f: @{(U32): U32}): U32 =>\n"
    "    f(42)\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ go(h: Helper, f: @{(U32): U32}): U32 =>\n"
    "    h.call_bare(f)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.go(Helper, @{(x: U32): U32 => x})";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_TRUE(run_noalloc_check());
  ASSERT_TRUE(all_errors_report("an indirect call (bare lambda)"))
    << errors_text();
}

// Runtime calls that never allocate. In these tests runtime functions are
// declarations, as in builds without runtime bitcode. Each test asserts that.

TEST_F(NoAllocLTOTest, NoAllocStackPromotedAllocationPasses)
{
  // HeapToStack moves the Pair to the stack, which leaves the pony_ctx call
  // that the allocation needed.
  const char* src =
    "class Pair\n"
    "  let a: U64\n"
    "  let b: U64\n"
    "  new create(a': U64, b': U64) =>\n"
    "    a = a'\n"
    "    b = b'\n"
    "  fun sum(): U64 => a + b\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ go(x: U64): U64 =>\n"
    "    Pair(x, 1).sum()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.go(2)";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_TRUE(runtime_function_is_declaration("pony_ctx"));
  ASSERT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocPointerFieldStorePasses)
{
  // Storing a pointer in a struct field calls ponyint_gc_native_store.
  const char* src =
    "struct S\n"
    "  var p: Pointer[U8] tag = Pointer[U8]\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ set(s: S, p: Pointer[U8] tag): U32 =>\n"
    "    s.p = p\n"
    "    0\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.set(S, Pointer[U8])";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_TRUE(runtime_function_is_declaration("ponyint_gc_native_store"));
  ASSERT_TRUE(
    runtime_function_is_called_from("ponyint_gc_native_store", "C$box_set"));
  ASSERT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocNativeStoreCallPasses)
{
  // Calls ponyint_gc_native_store by name, so that the test doesn't depend on
  // which Pony code makes the compiler call it.
  const char* src =
    "use @ponyint_gc_native_store[None](address: Pointer[U8] tag)\n"
    "\n"
    "class Helper\n"
    "  fun store(p: Pointer[U8] tag): U32 =>\n"
    "    @ponyint_gc_native_store(p)\n"
    "    0\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ go(h: Helper, p: Pointer[U8] tag): U32 =>\n"
    "    h.store(p)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.go(Helper, Pointer[U8])";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_TRUE(runtime_function_is_declaration("ponyint_gc_native_store"));
  ASSERT_TRUE(runtime_function_is_called_from("ponyint_gc_native_store",
    "Helper$box_store"));
  ASSERT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocNativeAliasCallPasses)
{
  // Calls ponyint_gc_native_alias by name, so that the test doesn't depend on
  // which Pony code makes the compiler call it.
  const char* src =
    "use @ponyint_gc_native_alias[None]()\n"
    "\n"
    "class Helper\n"
    "  fun alias(): U32 =>\n"
    "    @ponyint_gc_native_alias()\n"
    "    0\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ go(h: Helper): U32 =>\n"
    "    h.alias()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.go(Helper)";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_TRUE(runtime_function_is_declaration("ponyint_gc_native_alias"));
  ASSERT_TRUE(runtime_function_is_called_from("ponyint_gc_native_alias",
    "Helper$box_alias"));
  ASSERT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocAssertFailCallPasses)
{
  // The runtime calls ponyint_assert_fail only from its own code, so this test
  // calls it by name.
  const char* src =
    "use @ponyint_assert_fail[None](expr: Pointer[U8] tag,\n"
    "  file: Pointer[U8] tag, line: USize, func: Pointer[U8] tag)\n"
    "\n"
    "class Helper\n"
    "  fun fail(p: Pointer[U8] tag): U32 =>\n"
    "    @ponyint_assert_fail(p, p, 0, p)\n"
    "    0\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ go(h: Helper, p: Pointer[U8] tag): U32 =>\n"
    "    h.fail(p)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.go(Helper, Pointer[U8])";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_TRUE(runtime_function_is_declaration("ponyint_assert_fail"));
  ASSERT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocGcActorCallPasses)
{
  const char* src =
    "use @pony_ctx[Pointer[None]]()\n"
    "use @ponyint_gc_actor[Pointer[None]](ctx: Pointer[None])\n"
    "\n"
    "class Helper\n"
    "  fun current(): U32 =>\n"
    "    @ponyint_gc_actor(@pony_ctx())\n"
    "    0\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ go(h: Helper): U32 =>\n"
    "    h.current()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.go(Helper)";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_TRUE(runtime_function_is_declaration("ponyint_gc_actor"));
  ASSERT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocSanitizerCallsPass)
{
  // A sanitizer build instruments the runtime bitcode, so inlined runtime code
  // calls the sanitizers' functions. This test calls them by name.
  const char* src =
    "use @__asan_report_load8[None](address: Pointer[U8] tag)\n"
    "use @__tsan_read8[None](address: Pointer[U8] tag)\n"
    "use @__ubsan_handle_type_mismatch_v1[None](data: Pointer[U8] tag,\n"
    "  pointer: Pointer[U8] tag)\n"
    "\n"
    "class Helper\n"
    "  fun check(p: Pointer[U8] tag): U32 =>\n"
    "    @__asan_report_load8(p)\n"
    "    @__tsan_read8(p)\n"
    "    @__ubsan_handle_type_mismatch_v1(p, p)\n"
    "    0\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ go(h: Helper, p: Pointer[U8] tag): U32 =>\n"
    "    h.check(p)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.go(Helper, Pointer[U8])";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocCallContainingASanitizerNameFails)
{
  // Only a name that starts with a sanitizer's prefix is the sanitizer's.
  const char* src =
    "use @x__tsan_read8[None](address: Pointer[U8] tag)\n"
    "\n"
    "class Helper\n"
    "  fun check(p: Pointer[U8] tag): U32 =>\n"
    "    @x__tsan_read8(p)\n"
    "    0\n"
    "\n"
    "class C\n"
    "  fun \\noalloc\\ go(h: Helper, p: Pointer[U8] tag): U32 =>\n"
    "    h.check(p)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.go(Helper, Pointer[U8])";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_TRUE(run_noalloc_check());
  ASSERT_TRUE(all_errors_report("an FFI call")) << errors_text();
}

// A call to either allocator for a struct that starts with an embedded field
// is reported as a heap allocation, not as a call into unknown code.
TEST_F(NoAllocLTOTest, SharedStartAllocatorIsAHeapAllocation)
{
  struct allocator_t { const char* name; const char* size_type; };

  for(const allocator_t& allocator :
    {allocator_t{"pony_alloc_small_shared_start", "i32"},
      allocator_t{"pony_alloc_large_shared_start", "i64"}})
  {
    SCOPED_TRACE(allocator.name);
    std::string name = allocator.name;
    std::string size = allocator.size_type;
    llvm::LLVMContext ctx;
    llvm::SMDiagnostic error;
    std::string ir = "declare ptr @" + name + "(ptr, " + size + ")\n"
      "define ptr @make(ptr %ctx) #0 {\n"
      "  %p = call ptr @" + name + "(ptr %ctx, " + size + " 0)\n"
      "  ret ptr %p\n"
      "}\n"
      "attributes #0 = { \"pony.noalloc\" }\n";
    auto module = llvm::parseAssemblyString(ir, error, ctx);
    ASSERT_NE(nullptr, module) << error.getMessage().str();

    errors.clear();
    ctx.setDiagnosticHandlerCallBack(noalloc_diag_handler, &errors);
    llvm::ModuleAnalysisManager analyses;
    pony::NoAllocCheck().run(*module, analyses);
    ctx.setDiagnosticHandlerCallBack(nullptr, nullptr);

    EXPECT_EQ(1u, errors.size());
    EXPECT_TRUE(all_errors_report("a heap allocation")) << errors_text();
  }
}

// `T` with a `\noalloc\` method `f`, which each of the classes has with one of
// these default arguments. `callers` are the primitives that call `f` without
// the argument.
static std::string omitted_default_program(const char* type,
  const char* c_default, const char* d_default, const std::string& callers,
  const std::string& main)
{
  std::string param = std::string("x: ") + type;
  return "trait T\n"
    "  fun \\noalloc\\ f(" + param + " = " + c_default + "): U64\n"
    "class C is T\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ f(" + param + " = " + c_default + "): U64 => 1\n"
    "class D is T\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ f(" + param + " = " + d_default + "): U64 => 2\n"
    "class Object\n"
    "  let a: U64\n"
    "  new create(a': U64) => a = a'\n"
    // Not inlined, so that the object can't go on the stack.
    "primitive Make\n"
    "  fun \\noinline\\ apply(): Object => Object(1)\n"
    // This check looks at one module, and None is in another one.
    "primitive Nothing\n" + callers +
    "actor Main\n"
    "  new create(env: Env) =>\n" + main;
}

// A `\noalloc\` method that makes the call itself, and a method without
// `\noalloc\` that does.
static const char* const quiet_caller =
  "primitive Quiet\n"
  "  fun \\noalloc\\ apply(t: T box): U64 => t.f()\n";
static const char* const other_caller =
  "primitive Other\n"
  "  fun apply(t: T box): U64 => t.f()\n";

static const char* const fills_defaults_error =
  "a heap allocation. A call that omits arguments runs the default arguments, "
  "and converts the other arguments and the result. None of that is allowed to "
  "allocate here. If a default argument allocates, write the argument in the "
  "call";

// Calls through T, and not directly, because T has more classes than the
// compiler makes direct calls for.
static const char* const more_classes_main =
  "    Quiet(C)\n    Quiet(D)\n    Quiet(E1)\n    Quiet(E2)\n    Quiet(E3)\n";

static std::string more_classes(const char* type, const char* def)
{
  std::string src;

  for(const char* name : {"E1", "E2", "E3"})
  {
    src += "class " + std::string(name) + " is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ f(x: " + type + " = " + def + "): U64 => 3\n";
  }

  return src;
}

// A `\noalloc\` method that calls another method, which makes the call.
static const char* const indirect_caller =
  "primitive Quiet\n"
  "  fun \\noalloc\\ apply(t: T box): U64 => Inner(t)\n"
  "primitive Inner\n"
  "  fun apply(t: T box): U64 => t.f()\n";

TEST_F(NoAllocLTOTest, OmittedDefaultThatDoesNotAllocate)
{
  std::pair<const char*, const char*> cases[] = {
    {"U64", "7"}, {"F64", "1.5"}, {"Bool", "false"}, {"String", "\"x\""},
    {"(Nothing | U64)", "Nothing"}, {"U64", "(5 + 1)"}};

  for(auto& c : cases)
  {
    for(const char* caller : {quiet_caller, indirect_caller})
    {
      SCOPED_TRACE(std::string(c.first) + " = " + c.second + "\n" + caller);
      TearDown();
      SetUp();
      opt.release = true;
      std::string src = omitted_default_program(c.first, c.second, c.second,
        caller + more_classes(c.first, c.second), more_classes_main);
      TEST_COMPILE(src.c_str());
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }
  }
}

TEST_F(NoAllocLTOTest, OmittedDefaultThatReachCannotDecide)
{
  // Reach doesn't look into an `if` or a constructor that the program writes.
  // The check when linking finds that they don't allocate, but it can only do
  // that for a method that is marked for it. The order in which the program
  // reaches the callers doesn't matter.
  const char* other = "    Other(D)\n";

  for(const char* def : {"(if true then 3 else 4 end)", "Made.u()"})
  {
    for(bool first : {false, true})
    {
      SCOPED_TRACE(std::string(def) + (first ? ", other first" : ""));
      TearDown();
      SetUp();
      opt.release = true;
      std::string src = omitted_default_program("U64", def, def,
        std::string(quiet_caller) + other_caller + more_classes("U64", def) +
          "primitive Made\n"
          "  new create() => u()\n"
          "  fun u(): U64 => 5\n",
        first ? (std::string(other) + more_classes_main).c_str() :
          (std::string(more_classes_main) + other).c_str());
      TEST_COMPILE(src.c_str());
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }
  }
}

TEST_P(NoAllocTargetTest, OmittedDefaultThatNeedsABox)
{
  // A box for a U8 isn't on the heap: a 64-bit target needs none, and on a
  // 32-bit target LTO moves it to the stack.
  opt.release = true;
  std::string src = omitted_default_program("(U8 | Nothing)", "3", "3",
    quiet_caller + more_classes("(U8 | Nothing)", "3"), more_classes_main);
  TEST_COMPILE(src.c_str());
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, OmittedDefaultBehindAnIndirectCall)
{
  // The call isn't in the `\noalloc\` method itself, so the check finds the
  // default argument only through the methods that the call can run.
  struct { const char* type; const char* def; bool allocates; } cases[] = {
    {"Any", "Make()", true}, {"(U64 | Nothing)", "U64(3)", true},
    {"U64", "(if true then 3 else 4 end)", false}};

  for(auto& c : cases)
  {
    SCOPED_TRACE(std::string(c.type) + " = " + c.def);
    TearDown();
    SetUp();
    opt.release = true;
    std::string src = omitted_default_program(c.type, c.def, c.def,
      indirect_caller + more_classes(c.type, c.def), more_classes_main);
    TEST_COMPILE(src.c_str());
    EXPECT_EQ(c.allocates, run_noalloc_check()) << errors_text();

    if(c.allocates)
      EXPECT_TRUE(all_errors_are_behind_virtual_calls()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, OmittedArgumentBesideValueThatNeedsABox)
{
  // No `\noalloc\` method makes the call, so converting the default argument,
  // the other argument or the result can allocate.
  for(const char* signature : {
    "f(y: U64, x: (U64 | Nothing) = U64(3)): (U64 | Nothing)",
    "f(y: (U64 | Nothing), x: (U64 | Nothing) = Nothing): (U64 | Nothing)",
    "f(y: U64, x: (U64 | Nothing) = Nothing): U64"})
  {
    SCOPED_TRACE(signature);
    TearDown();
    SetUp();
    opt.release = true;
    std::string src =
      "trait T\n"
      "  fun f(y: U64, x: (U64 | Nothing) = Nothing): (U64 | Nothing)\n"
      "primitive Nothing\n";
    std::string main;

    for(const char* name : {"C1", "C2", "C3", "C4", "C5"})
    {
      src += "class " + std::string(name) + " is T\n"
        "  new create() => None\n"
        // Not inlined, so that an unused box stays.
        "  fun \\noalloc, noinline\\ " + signature + " => " +
        ((strstr(signature, "): U64") != NULL) ? "9" : "Nothing") + "\n";
      main += "    Other(" + std::string(name) + ")\n";
    }

    src += "primitive Other\n"
      "  fun apply(t: T box) => t.f(9)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + main;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, OmittedDefaultThatOmitsAnArgument)
{
  // Reach doesn't look into the `if` in the default argument that the inner
  // call runs. So the check when linking has to find that it doesn't allocate.

  // On a type parameter, the call runs D's method and no other.
  static const char* const on_type_parameter =
    "primitive Quiet\n"
    "  fun \\noalloc\\ apply[A: T #read](t: A): U64 => t.f()\n";
  std::string inner;

  for(const char* name : {"G1", "G2", "G3", "G4", "G5"})
  {
    inner += "primitive " + std::string(name) + " is G\n"
      "  fun \\noalloc\\ g(y: U64 = (if true then 3 else 4 end)): U64 => y\n";
  }

  for(bool generic : {false, true})
  {
    SCOPED_TRACE(generic);
    TearDown();
    SetUp();
    opt.release = true;
    std::string src = omitted_default_program("U64", "0", "Pick(2).g()",
      std::string(generic ? on_type_parameter : quiet_caller) +
        "trait val G\n"
        "  fun \\noalloc\\ g(y: U64 = 0): U64\n"
        "primitive Pick\n"
        "  fun \\noalloc, noinline\\ apply(n: U64): G =>\n"
        "    if n == 0 then G1 elseif n == 1 then G2 elseif n == 2 then G3\n"
        "    elseif n == 3 then G4 else G5 end\n" + inner +
        more_classes("U64", "0"),
      generic ? "    Quiet[D](D)" : more_classes_main);
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, OmittedArgumentOfPartialApplication)
{
  // The lambda leaves the argument out of its own call, and the default
  // argument that runs then leaves one out of a call through a trait. Each of
  // those calls runs for a \noalloc\ method.
  // Another caller of the lambda, without `\noalloc\`, can come first or last.
  for(const char* calls : {"Quiet()", "l(); o.go()", "o.go(); l()"})
  {
    for(bool allocates : {false, true})
    {
      SCOPED_TRACE(std::string(calls) + (allocates ? " allocates" : ""));
      TearDown();
      SetUp();
      opt.release = true;
      std::string inner;

      for(const char* name : {"G1", "G2", "G3", "G4", "G5"})
      {
        inner += "primitive " + std::string(name) + " is G\n"
          "  fun \\noalloc\\ g(y: U64 = " +
          (allocates ? "Make().a" : "(if true then 3 else 4 end)") +
          "): U64 => y\n";
      }

      std::string src =
        "class Object\n"
        "  let a: U64\n"
        "  new create(a': U64) => a = a'\n"
        "primitive Make\n"
        "  fun \\noinline\\ apply(): Object => Object(1)\n"
        "trait val G\n"
        "  fun \\noalloc\\ g(y: U64 = 0): U64\n"
        "primitive Pick\n"
        "  fun \\noalloc, noinline\\ apply(n: U64): G =>\n"
        "    if n == 0 then G1 elseif n == 1 then G2 elseif n == 2 then G3\n"
        "    elseif n == 3 then G4 else G5 end\n" + inner +
        "primitive P\n"
        "  fun \\noalloc\\ f(x: U64 = Pick(2).g()): U64 => x\n"
        "primitive Quiet\n"
        "  fun \\noalloc\\ apply(): U64 => (P~f())()\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    let l = P~f()\n"
        "    let o = object fun \\noalloc\\ go(): U64 => l() end\n"
        "    " + calls;
      TEST_COMPILE(src.c_str());
      EXPECT_EQ(run_noalloc_check(), allocates) << errors_text();
    }
  }
}

TEST_F(NoAllocLTOTest, OmittedDefaultThatAllocates)
{
  // The order in which the program reaches the callers doesn't matter.
  std::string other = "    Other(D)\n";

  for(bool first : {false, true})
  {
    SCOPED_TRACE(first);
    TearDown();
    SetUp();
    opt.release = true;
    std::string main = first ? other + more_classes_main :
      more_classes_main + other;
    std::string src = omitted_default_program("Any", "Nothing", "Make()",
      std::string(quiet_caller) + other_caller +
        more_classes("Any", "Nothing"), main.c_str());
    TEST_COMPILE(src.c_str());
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_report(fills_defaults_error)) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, OmittedDefaultInMethodOfTrait)
{
  // T's `caller` calls f. It runs only in a class that inherits it, so D's
  // default argument can allocate if D has a `caller` of its own.
  for(bool inherits : {false, true})
  {
    SCOPED_TRACE(inherits);
    TearDown();
    SetUp();
    opt.release = true;
    std::string src =
      "primitive Nothing\n"
      "class Object\n"
      "  let a: U64\n"
      "  new create(a': U64) => a = a'\n"
      "primitive Make\n"
      "  fun \\noinline\\ apply(): Object => Object(1)\n"
      "trait T\n"
      "  fun \\noalloc\\ caller(): U64 => f()\n"
      "  fun \\noalloc\\ f(x: Any = Nothing): U64 => 1\n"
      "class D is T\n"
      "  new create() => None\n" + std::string(inherits ? "" :
        "  fun \\noalloc\\ caller(): U64 => 2\n") +
      "  fun \\noalloc\\ f(x: Any = Make()): U64 => 2\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let t: T = D\n"
      "    t.caller()";
    TEST_COMPILE(src.c_str());
    EXPECT_EQ(inherits, run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, OmittedDefaultThatAllocatesForOtherCallers)
{
  // No `\noalloc\` method makes the call, so the default can allocate.
  opt.release = true;
  std::string src = omitted_default_program("Any", "Nothing", "Make()",
    other_caller,
    "    Other(C)\n    Other(D)");
  TEST_COMPILE(src.c_str());
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, DefaultWithFFICall)
{
  // The FFI call is an error only if a `\noalloc\` method leaves out the
  // argument. Main.create leaves it out too, but it isn't `\noalloc\`.
  for(const char* arg : {"", "1"})
  {
    SCOPED_TRACE(arg);
    TearDown();
    SetUp();
    opt.release = true;
    std::string src = std::string(
      "use @pony_os_errno[I32]()\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: I32 = @pony_os_errno()): I32 => x\n"
      "  fun \\noalloc\\ quiet(): I32 => f(") + arg + ")\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.quiet()\n"
      "    P.f()";
    TEST_COMPILE(src.c_str());
    bool left_out = arg[0] == '\0';
    EXPECT_EQ(left_out, run_noalloc_check()) << errors_text();
    EXPECT_EQ(left_out, all_errors_report("an FFI call")) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, ExtraDefaultThatAllocates)
{
  // The trait's method doesn't have D's parameter. Only a call in a `\noalloc\`
  // method makes its default argument an error.
  for(bool noalloc : {false, true})
  {
    SCOPED_TRACE(noalloc);
    TearDown();
    SetUp();
    opt.release = true;
    std::string src = std::string(
      "class Object\n"
      "  let a: U64\n"
      "  new create(a': U64) => a = a'\n"
      "primitive Make\n"
      "  fun \\noinline\\ apply(): Object => Object(1)\n"
      "trait T\n"
      "  fun \\noalloc\\ f(): U64\n"
      "class D is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ f(x: Any = Make()): U64 => 2\n"
      "primitive Caller\n"
      "  fun ") + (noalloc ? "\\noalloc\\ " : "") +
      "apply(t: T box): U64 => t.f()\n"
      "actor Main\n"
      "  new create(env: Env) => Caller(D)";
    TEST_COMPILE(src.c_str());
    EXPECT_EQ(noalloc, run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, ExtraDefaultInValuePattern)
{
  // The compiler can't tell that a call doesn't allocate, but the check when
  // linking can.
  for(bool allocates : {false, true})
  {
    SCOPED_TRACE(allocates);
    TearDown();
    SetUp();
    opt.release = true;
    std::string src = std::string(
      "class Object\n"
      "  let a: U64\n"
      "  new create(a': U64) => a = a'\n"
      "primitive Make\n"
      "  fun \\noinline\\ apply(): Any => ") +
      (allocates ? "Object(1)" : "Make") + "\n"
      "trait val SameAs\n"
      "  fun \\noalloc\\ eq(that: C box): Bool\n"
      "class val C is SameAs\n"
      "  new val create() => None\n"
      "  fun \\noalloc\\ eq(that: C box, x: Any = Make()): Bool => true\n"
      "class val E is SameAs\n"
      "  new val create() => None\n"
      "  fun \\noalloc\\ eq(that: C box): Bool => false\n"
      "primitive P\n"
      "  fun \\noalloc\\ v(p: SameAs, c: C): U8 =>\n"
      "    match c\n"
      "    | p => 1\n"
      "    else\n"
      "      0\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.v(E, C)\n"
      "    P.v(C, C)";
    TEST_COMPILE(src.c_str());
    EXPECT_EQ(allocates, run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, OmittedDefaultOfTypeThatHasOnlyOneMember)
{
  // Only `Both` can be the receiver. `One` has the method of only one member of
  // the intersection, and its default argument allocates.
  const char* src =
    "trait T1\n"
    "  fun \\noalloc\\ f(x: Any = Nothing): U64\n"
    "trait T2\n"
    "  fun \\noalloc\\ f(x: Any = Nothing): U64\n"
    "class Both is (T1 & T2)\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ f(x: Any = Nothing): U64 => 1\n"
    "primitive Nothing\n"
    "class Object\n"
    "  let a: U64\n"
    "  new create(a': U64) => a = a'\n"
    // Not inlined, so that the object can't go on the stack.
    "primitive Make\n"
    "  fun \\noinline\\ apply(): Object => Object(1)\n"
    "class One is T1\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ f(x: Any = Make()): U64 => 2\n"
    "primitive P\n"
    "  fun \\noalloc\\ apply(t: (T1 & T2)): U64 => t.f()\n"
    "  fun one(t: T1): U64 => t.f()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P(Both)\n"
    "    P.one(One)";

  opt.release = true;
  TEST_COMPILE(src);
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}

// The passes run on IR that LTO can produce, with the definition of a runtime
// function in the module.
class NoAllocIRTest : public testing::Test
{
protected:
  llvm::LLVMContext ctx;
  std::unique_ptr<llvm::Module> module;
  std::vector<std::string> errors;

  void parse(const char* ir)
  {
    llvm::SMDiagnostic error;
    module = llvm::parseAssemblyString(ir, error, ctx);
    ASSERT_NE(nullptr, module) << error.getMessage().str();
  }

  template <typename Pass> void run(Pass pass = Pass())
  {
    errors.clear();
    ctx.setDiagnosticHandlerCallBack(noalloc_diag_handler, &errors);
    llvm::PassBuilder PB;
    llvm::LoopAnalysisManager LAM;
    llvm::FunctionAnalysisManager FAM;
    llvm::CGSCCAnalysisManager CGAM;
    llvm::ModuleAnalysisManager MAM;
    PB.registerModuleAnalyses(MAM);
    PB.registerCGSCCAnalyses(CGAM);
    PB.registerFunctionAnalyses(FAM);
    PB.registerLoopAnalyses(LAM);
    PB.crossRegisterProxies(LAM, FAM, CGAM, MAM);
    pass.run(*module, MAM);
    ctx.setDiagnosticHandlerCallBack(nullptr, nullptr);
  }

  template <typename Pass> void run_cgscc(Pass pass = Pass())
  {
    errors.clear();
    ctx.setDiagnosticHandlerCallBack(noalloc_diag_handler, &errors);
    llvm::PassBuilder PB;
    llvm::LoopAnalysisManager LAM;
    llvm::FunctionAnalysisManager FAM;
    llvm::CGSCCAnalysisManager CGAM;
    llvm::ModuleAnalysisManager MAM;
    PB.registerModuleAnalyses(MAM);
    PB.registerCGSCCAnalyses(CGAM);
    PB.registerFunctionAnalyses(FAM);
    PB.registerLoopAnalyses(LAM);
    PB.crossRegisterProxies(LAM, FAM, CGAM, MAM);
    llvm::CGSCCPassManager CGPM;
    CGPM.addPass(std::move(pass));
    llvm::ModulePassManager MPM;
    MPM.addPass(llvm::createModuleToPostOrderCGSCCPassAdaptor(std::move(CGPM)));
    MPM.run(*module, MAM);
    ctx.setDiagnosticHandlerCallBack(nullptr, nullptr);
  }

  // Adds both stages of InlineHeldCheckedTargets as the ThinLTO pipeline does.
  static void add_inline_held(llvm::CGSCCPassManager& passes)
  {
    using Pass = pony::InlineHeldCheckedTargets;
    passes.addPass(Pass(Pass::Stage::First));
    pony::addHeapToStackPasses(passes);
    passes.addPass(Pass(Pass::Stage::Second));
  }

  void run_first_stage()
  {
    using Pass = pony::InlineHeldCheckedTargets;
    run_cgscc(Pass(Pass::Stage::First));
  }

  // InstCombine doesn't run before the second stage here, so it can't fold what
  // a test is about.
  void run_second_stage()
  {
    using Pass = pony::InlineHeldCheckedTargets;
    run_cgscc(Pass(Pass::Stage::Second));
  }

  // Visits each function `visits` times before its callers.
  void run_inline_held(int visits = 1)
  {
    llvm::CGSCCPassManager passes;

    for(int i = 0; i < visits; i++)
      add_inline_held(passes);

    run_cgscc(std::move(passes));
  }

  // Whether each call to `callee` in `caller` is marked noinline. Fails if
  // there is none.
  bool kept(const char* caller, const char* callee)
  {
    bool found = false;
    bool result = true;

    for(auto& block : *module->getFunction(caller))
    {
      for(auto& inst : block)
      {
        auto call = llvm::dyn_cast<llvm::CallBase>(&inst);

        if((call == nullptr) || (call->getCalledFunction() == nullptr) ||
          (call->getCalledFunction()->getName() != callee))
          continue;

        found = true;
        result &= call->getAttributes().hasFnAttr(llvm::Attribute::NoInline);
      }
    }

    EXPECT_TRUE(found) << caller << " doesn't call " << callee;
    return result;
  }

  unsigned count_calls(const char* caller, const char* callee)
  {
    unsigned count = 0;

    for(const llvm::Instruction& inst :
      llvm::instructions(module->getFunction(caller)))
    {
      const auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);

      if((call != nullptr) && (call->getCalledFunction() != nullptr) &&
        (call->getCalledFunction()->getName() == callee))
        count++;
    }

    return count;
  }

  bool has_call(const char* caller, const char* callee)
  {
    llvm::Function* fn = module->getFunction(caller);
    EXPECT_NE(nullptr, fn) << caller;
    if(fn == nullptr)
      return false;
    for(auto& inst : llvm::instructions(*fn))
      if(auto* cb = llvm::dyn_cast<llvm::CallBase>(&inst))
        if(auto* c = cb->getCalledFunction())
          if(c->getName() == callee)
            return true;
    return false;
  }

  size_t count_loads(const char* name)
  {
    size_t count = 0;
    for(auto& inst : llvm::instructions(*module->getFunction(name)))
      if(llvm::isa<llvm::LoadInst>(inst))
        count++;
    return count;
  }

  bool has_tr_attr(const char* caller, const char* callee)
  {
    llvm::Function* fn = module->getFunction(caller);
    EXPECT_NE(nullptr, fn) << caller;
    if(fn == nullptr)
      return false;
    for(auto& inst : llvm::instructions(*fn))
      if(auto* cb = llvm::dyn_cast<llvm::CallBase>(&inst))
        if(auto* c = cb->getCalledFunction())
          if((c->getName() == callee) &&
            cb->getAttributes().hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE))
            return true;
    return false;
  }

  bool has_alloc(const char* name)
  {
    llvm::Function* fn = module->getFunction(name);
    EXPECT_NE(nullptr, fn) << name;
    if(fn == nullptr)
      return false;
    for(auto& inst : llvm::instructions(*fn))
      if(pony::RemoveNativeStoreChecksOfNewObjects::is_heap_allocation(&inst))
        return true;
    return false;
  }
};

TEST_F(NoAllocIRTest, KeepsCCallsThatNoAllocMethodsReach)
{
  parse(
    "define ptr @pony_ctx() { ret ptr null }\n"
    "define ptr @ponyint_gc_actor(ptr %c) { ret ptr null }\n"
    "define ptr @pony_create() { ret ptr null }\n"
    "define void @method() #0 {\n"
    "  %c = call ptr @pony_ctx()\n"
    "  call ptr @ponyint_gc_actor(ptr %c)\n"
    "  call void @helper()\n"
    "  ret void\n"
    "}\n"
    "define void @helper() #1 {\n"
    "  call ptr @pony_create()\n"
    "  ret void\n"
    "}\n"
    "define void @other() #1 {\n"
    "  call ptr @pony_create()\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n");
  run<pony::KeepNoAllocCalls>();

  EXPECT_TRUE(kept("helper", "pony_create"));
  EXPECT_FALSE(kept("method", "helper"));
  EXPECT_FALSE(kept("method", "pony_ctx"));
  EXPECT_FALSE(kept("method", "ponyint_gc_actor"));
  EXPECT_FALSE(kept("other", "pony_create"));
}

TEST_F(NoAllocIRTest, AllowsGcActorAndCtxCopies)
{
  // KeepGcActor clones available_externally ponyint_gc_actor and pony_ctx when
  // their address is taken. KeepNoAllocCalls, InlineHeldCheckedTargets, and
  // NoAllocCheck must treat those copies as non-allocating runtime helpers
  // rather than disallowed FFI calls.
  parse(
    "define internal ptr @ctx_copy() \"" PONY_ATTR_PONY_CTX_COPY "\" {\n"
    "  ret ptr null\n"
    "}\n"
    "define internal ptr @actor_copy(ptr %c) noipa \""
    PONY_ATTR_GC_ACTOR_COPY "\" {\n"
    "  ret ptr %c\n"
    "}\n"
    "define internal void @helper() #1 {\n"
    "  %c = call ptr @ctx_copy()\n"
    "  %a = call ptr @actor_copy(ptr %c)\n"
    "  ret void\n"
    "}\n"
    "define void @method() #0 {\n"
    "  call void @helper() noinline \""
    PONY_ATTR_TARGET_REACH_NOINLINE "\"\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n");

  run<pony::KeepNoAllocCalls>();
  EXPECT_FALSE(kept("helper", "ctx_copy"));
  EXPECT_FALSE(kept("helper", "actor_copy"));

  // InlineHeldCheckedTargets strips target_reach_noinline and inlines @helper
  // only when @ctx_copy and @actor_copy are not classified as FFI calls.
  run_inline_held();
  EXPECT_FALSE(has_tr_attr("method", "helper"));
  EXPECT_FALSE(has_call("method", "helper"));

  run<pony::NoAllocCheck>();
  EXPECT_TRUE(errors.empty()) << (errors.empty() ? "" : errors[0]);
}

TEST_F(NoAllocIRTest, KeepsCCallsBehindAnIndirectCall)
{
  // LTO can find out what %fn is after this pass has run.
  parse(
    "define void @c_function() { ret void }\n"
    "@vtable = constant [2 x ptr] [ptr @target, ptr @other_type]\n"
    "define void @method(ptr %fn) #0 {\n"
    "  call void %fn(ptr null)\n"
    "  ret void\n"
    "}\n"
    "define void @target(ptr %this) #1 {\n"
    "  call void @c_function()\n"
    "  ret void\n"
    "}\n"
    "define void @other_type(i32 %x) #1 {\n"
    "  call void @c_function()\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n");
  run<pony::KeepNoAllocCalls>();

  EXPECT_TRUE(kept("target", "c_function"));
  EXPECT_FALSE(kept("other_type", "c_function"));
}

TEST_F(NoAllocIRTest, KeepsCCallsBehindAMarkedIndirectCall)
{
  // LTO can find out what a marked call runs. If ThinLTO imported that
  // function, LTO can inline it into the caller, whose body gets checked.
  parse(
    "define void @c_function() { ret void }\n"
    "@vtable = constant [2 x ptr] [ptr @target, ptr @other]\n"
    "define void @method(ptr %fn) #0 {\n"
    "  call void %fn(ptr null) #2\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @target(ptr %this) #0 {\n"
    "  call void @c_function()\n"
    "  ret void\n"
    "}\n"
    "define void @other(ptr %this) #1 {\n"
    "  call void @c_function()\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { \"pony.noalloc\" }\n");
  run<pony::KeepNoAllocCalls>();

  EXPECT_TRUE(kept("target", "c_function"));
  // Codegen only marks a call that can run this if it can't allocate.
  EXPECT_FALSE(kept("other", "c_function"));
}

TEST_F(NoAllocIRTest, KeepsCCallsInMergedFunctions)
{
  // LLVM can merge a method that takes an integer into one that takes a
  // pointer. Calls keep the type of the method that they called.
  parse(
    "target datalayout = \"e-p:64:64\"\n"
    "define void @c_function() { ret void }\n"
    "@vtable = constant [3 x ptr] "
      "[ptr @merged, ptr @merged_tuple, ptr @other]\n"
    "define void @direct() #0 {\n"
    "  call void @only_direct(i64 1)\n"
    "  ret void\n"
    "}\n"
    "define void @indirect(ptr %fn) #0 {\n"
    "  call void %fn(ptr null, i64 1)\n"
    "  ret void\n"
    "}\n"
    "define void @indirect_tuple(ptr %fn) #0 {\n"
    "  call void %fn(ptr null, { i64, { i64, i32 } } zeroinitializer)\n"
    "  ret void\n"
    "}\n"
    "define void @merged_tuple(ptr %this, { i64, { ptr, i32 } } %x) #1 {\n"
    "  call void @c_function()\n"
    "  ret void\n"
    "}\n"
    "define void @other(ptr %x) #1 {\n"
    "  call void @c_function()\n"
    "  ret void\n"
    "}\n"
    "define void @only_direct(ptr %x) #1 {\n"
    "  call void @c_function()\n"
    "  ret void\n"
    "}\n"
    "define void @merged(ptr %this, ptr %x) #1 {\n"
    "  call void @c_function()\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n");
  run<pony::KeepNoAllocCalls>();

  EXPECT_TRUE(kept("only_direct", "c_function"));
  EXPECT_TRUE(kept("merged", "c_function"));
  EXPECT_TRUE(kept("merged_tuple", "c_function"));
  // An indirect call with the type of the direct call could reach this
  // function.
  EXPECT_FALSE(kept("other", "c_function"));
}

TEST_F(NoAllocIRTest, CallToAMergedFunctionIsNotAnIndirectCall)
{
  parse(
    "%A = type { i32, i64 }\n"
    "%B = type { i32, i64 }\n"
    "define void @method(%B %x) #0 {\n"
    "  call void @merged(%B %x)\n"
    "  ret void\n"
    "}\n"
    "define void @merged(%A %x) #1 { ret void }\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n");
  run<pony::NoAllocCheck>();
  EXPECT_TRUE(errors.empty()) << errors[0];
}

TEST_F(NoAllocIRTest, KeepsTheBodyOfAnImportedFunction)
{
  // ThinLTO imports a function of another module with this linkage, and drops
  // the body before the check. @marked can be inlined into @method.
  parse(
    "declare void @take(ptr)\n"
    "define void @method() #0 {\n"
    "  call void @imported()\n"
    "  call void @take(ptr @imported)\n"
    "  call void @ordinary()\n"
    "  call void @marked() #0\n"
    "  ret void\n"
    "}\n"
    "@table = constant [2 x ptr] [ptr @imported, ptr @ordinary]\n"
    "define available_externally void @ordinary() unnamed_addr #1 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imported() #1 { ret void }\n"
    "define available_externally void @marked() #0 {\n"
    "  call void @from_marked()\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @from_marked() #1 { ret void }\n"
    "define available_externally void @unrelated() #1 { ret void }\n"
    "define void @other() #1 {\n"
    "  call void @unrelated()\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n");
  run<pony::KeepNoAllocCalls>();

  for(const char* name : {"imported", "from_marked"})
  {
    SCOPED_TRACE(name);
    // Bare method keeps its original symbol and body; direct/checked calls use
    // the internal copy.
    auto* orig = module->getFunction(name);
    ASSERT_NE(nullptr, orig);
    EXPECT_TRUE(orig->hasAvailableExternallyLinkage());
    EXPECT_FALSE(orig->isDeclaration());
    auto* copy = module->getFunction(std::string(name) + ".noalloc_copy");
    ASSERT_NE(nullptr, copy);
    EXPECT_TRUE(copy->hasInternalLinkage());
    EXPECT_NE(nullptr, copy->getMetadata(PONY_MD_NOALLOC_CHECKED_COPY));
    EXPECT_FALSE(copy->hasFnAttribute(PONY_ATTR_CHECKED_ONLY));
  }

  EXPECT_EQ(2u, module->getFunction("imported")->getNumUses());
  EXPECT_FALSE(kept("method", "imported.noalloc_copy"));

  // The address of an ordinary method doesn't matter. The table keeps pointing
  // to a function with a body, so LTO can still inline a call through it.
  auto ordinary = module->getFunction("ordinary");
  EXPECT_TRUE(ordinary->hasInternalLinkage());
  EXPECT_EQ(2u, ordinary->getNumUses());
  EXPECT_FALSE(module->getFunction("marked")->isDeclaration());
  EXPECT_FALSE(module->getFunction("unrelated")->isDeclaration());

  run<llvm::EliminateAvailableExternallyPass>();
  EXPECT_TRUE(module->getFunction("imported")->isDeclaration());
  EXPECT_FALSE(
    module->getFunction("imported.noalloc_copy")->isDeclaration());
}

// Nothing in this module needs the check, so it needs no copies.
TEST_F(NoAllocIRTest, NoCopiesWithoutANoAllocMethodInTheModule)
{
  parse(
    "define void @caller() #1 {\n"
    "  call void @marked() #0\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @marked() #0 {\n"
    "  call void @big()\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @big() #1 { ret void }\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n");
  run<pony::KeepNoAllocCalls>();
  EXPECT_TRUE(module->getFunction("big")->hasAvailableExternallyLinkage());
}

TEST_F(NoAllocIRTest, KeptCCallIsAnFFICall)
{
  // The body of @c_function doesn't allocate, but a build in which LTO can't
  // see the body can't know that. Both have to give the same result.
  const char* ir =
    "define void @c_function() { ret void }\n"
    "define void @method() #0 {\n"
    "  call void @c_function()\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n";
  parse(ir);
  run<pony::KeepNoAllocCalls>();
  run<pony::NoAllocCheck>();
  ASSERT_EQ(1u, errors.size());
  EXPECT_NE(std::string::npos, errors[0].find("an FFI call")) << errors[0];
}

TEST_F(NoAllocIRTest, FunctionThatNeedsTheFFIPasses)
{
  // Its caller passes too, also if the function isn't \noalloc\.
  const std::string ir =
    "declare ptr @pony_alloc(ptr, i64)\n"
    "define ptr @needs_ffi(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc(ptr %ctx, i64 32)\n"
    "  ret ptr %p\n"
    "}\n"
    "define ptr @caller(ptr %ctx) #1 {\n"
    "  %p = call ptr @needs_ffi(ptr %ctx)\n"
    "  ret ptr %p\n"
    "}\n"
    "attributes #1 = { \"pony.noalloc\" \"pony.generated\" }\n";

  for(const char* noalloc : {"\"pony.noalloc\"", ""})
  {
    parse((ir + "attributes #0 = { noinline " + noalloc +
      " \"pony.needs_ffi\" \"pony.generated\" }\n").c_str());
    run<pony::NoAllocCheck>();
    EXPECT_TRUE(errors.empty()) << errors[0];
  }

  parse((ir + "attributes #0 = { noinline \"pony.noalloc\" "
    "\"pony.generated\" }\n").c_str());
  run<pony::NoAllocCheck>();
  ASSERT_EQ(1u, errors.size());
  EXPECT_NE(std::string::npos, errors[0].find("needs_ffi")) << errors[0];
}

TEST_F(NoAllocIRTest, CallThatCodegenMarkedPasses)
{
  parse(
    "define i64 @method(ptr %fn) #0 {\n"
    "  %r = call i64 %fn(ptr null) #0\n"
    "  ret i64 %r\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" }\n");
  run<pony::NoAllocCheck>();
  EXPECT_TRUE(errors.empty()) << errors[0];
}

TEST_F(NoAllocIRTest, FollowsVirtualCallsToTheirTargets)
{
  // The two tables with the name "m" are from two modules. @method calls it
  // through a function that isn't checked.
  const char* start =
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "@a = private constant [2 x ptr] [ptr @good, ptr @marked], "
      "!pony.virtual.targets !0\n"
    "@b = private constant [1 x ptr] [ptr @second], "
      "!pony.virtual.targets !2\n"
    "@c = private constant [1 x ptr] [ptr @bad], !pony.virtual.targets !1\n"
    "define void @good(ptr %this) #1 { ret void }\n"
    "define void @marked(ptr %this) #0 { ret void }\n"
    "define void @bad(ptr %this) #1 {\n"
    "  %r = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define void @helper(ptr %fn) #1 {\n"
    "  call void %fn(ptr null) #2\n"
    "  ret void\n"
    "}\n"
    "define void @method(ptr %fn) #0 {\n"
    "  call void @helper(ptr %fn)\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "!0 = !{!\"m\", !\"good\", !\"marked\"}\n"
    "!1 = !{!\"n\", !\"bad\"}\n"
    "!2 = !{!\"m\", !\"second\"}\n";
  const char* prefix =
    "function 'method' is marked \\noalloc\\ but performs ";

  struct { const char* name; const char* second; const char* error; } cases[] = {
    {"m", "{ ret void }", nullptr},
    {"m", "{\n  call void @bad(ptr null)\n  ret void\n}",
      "a heap allocation in 'second', which a virtual call can run"},
    {"n", "{ ret void }",
      "a heap allocation in 'bad', which a virtual call can run"},
    // No table has this name.
    {"o", "{ ret void }", "a virtual call that can allocate"}};

  for(auto& c : cases)
  {
    SCOPED_TRACE(std::string(c.name) + " " + c.second);
    std::string ir = std::string(start) +
      "define void @second(ptr %this) #1 " + c.second + "\n"
      "attributes #2 = { \"pony.virtual_call\"=\"" + c.name + "\" }\n";
    parse(ir.c_str());
    run<pony::NoAllocCheck>();

    if(c.error == nullptr)
    {
      EXPECT_TRUE(errors.empty()) << errors[0];
    } else {
      ASSERT_EQ(1u, errors.size());
      EXPECT_EQ(std::string(prefix) + c.error, errors[0]);
    }
  }
}

TEST_F(NoAllocIRTest, CannotFollowVirtualCallToAnotherModule)
{
  parse(
    "@table = private constant [1 x ptr] [ptr @other], "
      "!pony.virtual.targets !0\n"
    "declare void @other(ptr) #1\n"
    "define void @method(ptr %fn) #0 {\n"
    "  call void %fn(ptr null) #2\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { \"pony.virtual_call\"=\"m\" }\n"
    "!0 = !{!\"m\", !\"other\"}\n");
  run<pony::NoAllocCheck>();
  ASSERT_EQ(1u, errors.size());
  EXPECT_EQ("function 'method' is marked \\noalloc\\ but performs "
    "a virtual call that can allocate", errors[0]);
}

TEST_F(NoAllocIRTest, ErrorHasTheNameThatCodegenGaveTheTarget)
{
  // LLVM merged the function of the table with an equal one.
  parse(
    "@table = private constant [1 x ptr] [ptr @equal], "
      "!pony.virtual.targets !0\n"
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "define void @equal(ptr %this) #1 {\n"
    "  %r = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define void @method(ptr %fn) #0 {\n"
    "  call void %fn(ptr null) #2\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { \"pony.virtual_call\"=\"m\" }\n"
    "!0 = !{!\"m\", !\"target\"}\n");
  run<pony::NoAllocCheck>();
  ASSERT_EQ(1u, errors.size());
  EXPECT_EQ("function 'method' is marked \\noalloc\\ but performs "
    "a heap allocation in 'target', which a virtual call can run", errors[0]);
}

TEST_F(NoAllocIRTest, ReportsEachMethodThatReachesARecursiveCycle)
{
  // @a and @b call each other, and @b allocates after its call to @a.
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "define void @a() #1 {\n"
    "  call void @b()\n"
    "  ret void\n"
    "}\n"
    "define void @b() #1 {\n"
    "  call void @a()\n"
    "  %r = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define void @calls_b() #0 {\n"
    "  call void @b()\n"
    "  ret void\n"
    "}\n"
    "define void @calls_a() #0 {\n"
    "  call void @a()\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n");
  run<pony::NoAllocCheck>();
  ASSERT_EQ(2u, errors.size());
  EXPECT_NE(std::string::npos, errors[0].find("function 'calls_b' "));
  EXPECT_NE(std::string::npos, errors[1].find("function 'calls_a' "));
}

TEST_F(NoAllocIRTest, KeepsTheBodyOfAnImportedVirtualTarget)
{
  // The copy has no record of its own.
  parse(
    "define available_externally void @imported() unnamed_addr #0 {\n"
    "  ret void\n"
    "}\n"
    "define void @method() #1 {\n"
    "  call void @imported()\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.virtual_target\"=\"imported\" "
      "\"pony.generated\" }\n"
    "attributes #1 = { \"pony.noalloc\" \"pony.generated\" }\n");
  run<pony::KeepNoAllocCalls>();
  auto imported = module->getFunction("imported");
  EXPECT_TRUE(imported->hasInternalLinkage());
  EXPECT_FALSE(imported->hasFnAttribute("pony.virtual_target"));
}

TEST_F(NoAllocIRTest, ThinLTOChecksTheCallsThatAreLeft)
{
  // One module has the \noalloc\ method, and the other one the functions that a
  // call through the vtable could run before LTO. @good only makes a call that
  // could run @nested, and @loops one that could run itself. LTO removed
  // @removed.
  const char* const targets =
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "define void @good() #0 { ret void }\n"
    "define void @bad() #1 {\n"
    "  %r = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define void @nested(ptr %fn) #2 {\n"
    "  call void @helper(ptr %fn)\n"
    "  ret void\n"
    "}\n"
    "define void @helper(ptr %fn) #4 {\n"
    "  call void %fn() \"pony.recorded_call\"=\"to_bad\"\n"
    "  ret void\n"
    "}\n"
    "define void @loops(ptr %fn) #3 {\n"
    "  call void %fn() \"pony.recorded_call\"=\"to_loops\"\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.virtual_target\"=\"good\" "
      "\"pony.generated\" }\n"
    "attributes #1 = { \"pony.virtual_target\"=\"bad\" "
      "\"pony.generated\" }\n"
    "attributes #2 = { \"pony.virtual_target\"=\"nested\" "
      "\"pony.generated\" }\n"
    "attributes #3 = { \"pony.virtual_target\"=\"loops\" "
      "\"pony.generated\" }\n"
    "attributes #4 = { \"pony.generated\" }\n"
    "!pony.call.targets = !{!0, !1, !2, !3}\n"
    "!0 = !{!\"to_bad\", !\"good\", !\"Good\", !\"bad\", !\"Bad\"}\n"
    "!1 = !{!\"to_nested\", !\"good\", !\"Good\", !\"nested\", !\"Nested\"}\n"
    "!2 = !{!\"to_loops\", !\"loops\", !\"Loops\"}\n"
    "!3 = !{!\"to_removed\", !\"good\", !\"Good\", !\"removed\", "
      "!\"Removed\"}\n";

  const char* const method =
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "declare void @good()\n"
    "declare void @bad()\n"
    "declare void @bad.llvm.123()\n"
    "declare void @removed()\n"
    "declare void @unlisted()\n"
    "declare void @has_own_check() #0\n"
    "define internal void @copy() #1 { ret void }\n"
    "define internal void @bad_copy() #1 {\n"
    "  %r = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define internal void @defaults(ptr %fn) #2 {\n"
    "  call void %fn() \"pony.recorded_call\"=\"to_bad\"\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { \"pony.generated\" \"pony.fills_defaults\" }\n"
    "!pony.call.targets = !{}\n";

  const std::string start =
    "function 'method' is marked \\noalloc\\ but performs ";
  const std::string end = "', which a virtual call can run";

  struct
  {
    // What LTO left of the call in the method, and its PONY_ATTR_RECORDED_CALL.
    const char* call;
    const char* list;
    std::string error;
  } cases[] =
  {
    {"", "to_bad", ""},
    {"%fn()", "to_bad", "a heap allocation in 'Bad" + end},
    {"%fn()", "to_nested", "a heap allocation in 'Nested" + end},
    {"%fn()", "to_loops", ""},
    {"%fn()", "to_removed", ""},
    {"%fn()", "unknown", "a virtual call that can allocate"},
    {"@good()", "to_bad", ""},
    {"@bad()", "to_bad", "a heap allocation in 'Bad" + end},
    {"@bad.llvm.123()", "to_bad", "a heap allocation in 'Bad" + end},
    {"@removed()", "to_removed", "a virtual call that can allocate"},
    // Something that codegen didn't list, so it can be anything in the list.
    {"@unlisted()", "to_bad", "a heap allocation in 'Bad" + end},
    {"@unlisted()", "to_loops", ""},
    {"@has_own_check()", "to_bad", ""},
    {"@copy()", "to_bad", ""},
    {"@bad_copy()", "to_bad", "a heap allocation"},
    {"@defaults(ptr %fn)", "to_nested",
      "a heap allocation in 'Bad" + end + ". A call that omits arguments "},
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(std::string(c.call) + " " + c.list);
    std::string body = "define void @method(ptr %fn) #0 {\n";

    if(c.call[0] != '\0')
      body += std::string("  call void ") + c.call +
        " \"pony.recorded_call\"=\"" + c.list + "\"\n";

    body += "  ret void\n}\n";
    std::string caller = body + method;

    // The modules can end in any order.
    for(bool caller_first : {false, true})
    {
      for(bool is_caller : {caller_first, !caller_first})
      {
        parse(is_caller ? caller.c_str() : targets);
        run<pony::NoAllocCheck>();
        EXPECT_TRUE(errors.empty()) << errors[0];
      }

      std::vector<std::string> found = pony::noalloc_errors();

      if(c.error.empty())
      {
        EXPECT_TRUE(found.empty()) << found[0];
      } else {
        ASSERT_EQ(1u, found.size());
        std::string expected = start + c.error;
        EXPECT_EQ(expected, found[0].substr(0,
          (c.error.back() == ' ') ? expected.size() : std::string::npos));
      }

      EXPECT_TRUE(pony::noalloc_errors().empty());
    }
  }
}

TEST_F(NoAllocIRTest, ThinLTOCombinesTheRecordsOfOneSymbol)
{
  // LTO can make a copy of a function for some of its callers. @first and
  // @second call each other, and only @second makes a virtual call.
  const char* const list =
    "!pony.call.targets = !{!0}\n"
    "!0 = !{!\"m\", !\"target\", !\"Target\"}\n";
  std::string clean = std::string(
    "define void @target() \"pony.virtual_target\"=\"target\" "
      "\"pony.generated\" {\n"
    "  ret void\n"
    "}\n") + list;
  std::string allocates = std::string(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "define void @target.specialized.1() \"pony.virtual_target\"=\"target\" "
      "\"pony.generated\" {\n"
    "  %r = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  ret void\n"
    "}\n") + list;
  std::string methods = std::string(
    "define void @first(ptr %fn) #0 {\n"
    "  call void @second(ptr %fn)\n"
    "  ret void\n"
    "}\n"
    "define void @second(ptr %fn) #0 {\n"
    "  call void @first(ptr %fn)\n"
    "  call void %fn() \"pony.recorded_call\"=\"m\"\n"
    "  ret void\n"
    "}\n"
    "define void @calls_first(ptr %fn) #1 {\n"
    "  call void @first(ptr %fn)\n"
    "  ret void\n"
    "}\n"
    "define void @calls_second(ptr %fn) #1 {\n"
    "  call void @second(ptr %fn)\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.generated\" }\n"
    "attributes #1 = { \"pony.noalloc\" \"pony.generated\" }\n") + list;

  std::string modules[] = {clean, allocates, methods};
  int order[] = {0, 1, 2};

  do
  {
    for(int i : order)
    {
      parse(modules[i].c_str());
      run<pony::NoAllocCheck>();
      EXPECT_TRUE(errors.empty()) << errors[0];
    }

    std::vector<std::string> found = pony::noalloc_errors();
    ASSERT_EQ(2u, found.size());

    for(int i : {0, 1})
      EXPECT_EQ(std::string("function 'calls_") + ((i == 0) ? "first" :
        "second") + "' is marked \\noalloc\\ but performs a heap allocation "
        "in 'Target', which a virtual call can run", found[i]);
  } while(std::next_permutation(order, order + 3));
}

TEST_F(NoAllocIRTest, ThinLTOErrorsAreSorted)
{
  auto check = [&](std::vector<std::string> methods)
  {
    for(auto& method : methods)
    {
      parse(("declare ptr @pony_alloc_small(ptr, i32)\n"
        "define void @" + method + "() #0 {\n"
        "  %r = call ptr @pony_alloc_small(ptr null, i32 0)\n"
        "  ret void\n"
        "}\n"
        "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
        "!pony.call.targets = !{}\n").c_str());
      run<pony::NoAllocCheck>();
      EXPECT_TRUE(errors.empty()) << errors[0];
    }

    return pony::noalloc_errors();
  };

  std::vector<std::string> found = check({"b", "c", "a"});
  ASSERT_EQ(3u, found.size());
  EXPECT_NE(std::string::npos, found[0].find("function 'a' "));
  EXPECT_NE(std::string::npos, found[1].find("function 'b' "));
  EXPECT_NE(std::string::npos, found[2].find("function 'c' "));
  EXPECT_EQ(found, check({"a", "b", "c"}));
}

TEST_F(NoAllocIRTest, KeepsUncheckedCallsToMethodsWithRecordedCalls)
{
  // LTO can find out in @method that the call runs a copy that lost its
  // allocation. In @unchecked, the call would still run the original.
  parse(
    "define void @method(ptr %fn) #0 {\n"
    "  call void @helper(ptr %fn)\n"
    "  ret void\n"
    "}\n"
    "define void @helper(ptr %fn) #1 {\n"
    "  call void %fn() \"pony.recorded_call\"=\"m\"\n"
    "  ret void\n"
    "}\n"
    "define void @harmless(ptr %fn) #0 { ret void }\n"
    "define void @runs_method(ptr %fn) #0 {\n"
    "  call void @passes_on(ptr %fn)\n"
    "  ret void\n"
    "}\n"
    "define void @passes_on(ptr %fn) #1 {\n"
    "  call void @method(ptr %fn) \"pony.noalloc\"\n"
    "  ret void\n"
    "}\n"
    "define void @checked(ptr %fn) #0 {\n"
    "  call void @method(ptr %fn) \"pony.noalloc\"\n"
    "  ret void\n"
    "}\n"
    "define void @unchecked(ptr %fn) #1 {\n"
    "  call void @method(ptr %fn) \"pony.noalloc\"\n"
    "  call void @harmless(ptr %fn) \"pony.noalloc\"\n"
    "  call void @runs_method(ptr %fn) \"pony.noalloc\"\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n");
  run<pony::KeepNoAllocCalls>();
  EXPECT_FALSE(kept("checked", "method"));
  EXPECT_TRUE(kept("unchecked", "method"));
  EXPECT_FALSE(kept("unchecked", "harmless"));
  EXPECT_TRUE(kept("unchecked", "runs_method"));
}

TEST_F(NoAllocIRTest, ChecksACopyOfAHelperThatKeepsItsCalls)
{
  // Checked and unchecked code call @helper, which calls @method through @next.
  // @plain never gets to @method. @temporary has an allocation that LTO can
  // still remove, and a recorded call. A call that isn't left after LTO could
  // run @target, so nobody may look at the result of its check.
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "define void @method(ptr %fn) #0 {\n"
    "  call void %fn() \"pony.recorded_call\"=\"m\"\n"
    "  ret void\n"
    "}\n"
    "define void @temporary(ptr %fn) #0 {\n"
    "  %r = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  call void %fn() \"pony.recorded_call\"=\"m\"\n"
    "  ret void\n"
    "}\n"
    "define void @helper(ptr %fn) #1 {\n"
    "  call void @next(ptr %fn)\n"
    "  call void @plain()\n"
    "  ret void\n"
    "}\n"
    "define void @next(ptr %fn) #1 {\n"
    "  call void @method(ptr %fn) \"pony.noalloc\"\n"
    "  call void @helper(ptr %fn)\n"
    "  ret void\n"
    "}\n"
    "define void @plain() #1 { ret void }\n"
    "define void @target(ptr %fn) #2 {\n"
    "  call void @method(ptr %fn) \"pony.noalloc\"\n"
    "  ret void\n"
    "}\n"
    "define void @checked(ptr %fn) #0 {\n"
    "  call void @helper(ptr %fn)\n"
    "  call void @target(ptr %fn)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imported(ptr %fn) unnamed_addr #0 {\n"
    "  call void @method(ptr %fn) \"pony.noalloc\"\n"
    "  ret void\n"
    "}\n"
    "define void @unchecked(ptr %fn) #1 {\n"
    "  call void @helper(ptr %fn)\n"
    "  call void @temporary(ptr %fn) \"pony.noalloc\"\n"
    "  call void @imported(ptr %fn) \"pony.noalloc\"\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { \"pony.virtual_target\"=\"target\" "
      "\"pony.generated\" }\n");
  run<pony::KeepNoAllocCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  // Non-noinline local virtual target @target keeps its checked body under
  // PONY_ATTR_HELD_CHECKED while its unchecked snapshot keeps @method noinline.
  auto* target = module->getFunction("target");
  ASSERT_NE(nullptr, target);
  EXPECT_TRUE(target->hasFnAttribute(PONY_ATTR_HELD_CHECKED));
  EXPECT_TRUE(target->hasFnAttribute(llvm::Attribute::NoInline));
  EXPECT_TRUE(target->hasFnAttribute(llvm::Attribute::NoDuplicate));
  EXPECT_TRUE(target->hasFnAttribute(llvm::Attribute::NoIPA));
  EXPECT_FALSE(kept("target", "method"));
  EXPECT_TRUE(kept("target.noalloc_unchecked", "method"));
  EXPECT_FALSE(kept("checked", "target.noalloc_copy"));
  EXPECT_FALSE(kept("target.noalloc_copy", "method"));
  EXPECT_FALSE(module->getFunction("target.noalloc_copy")
    ->hasFnAttribute("pony.virtual_target"));
  EXPECT_TRUE(module->getFunction("target.noalloc_copy")
    ->hasFnAttribute(PONY_ATTR_CHECKED_ONLY));
  EXPECT_FALSE(kept("checked", "helper.noalloc_copy"));
  EXPECT_FALSE(kept("helper.noalloc_copy", "next.noalloc_copy"));
  EXPECT_FALSE(kept("helper.noalloc_copy", "plain"));
  EXPECT_FALSE(kept("next.noalloc_copy", "method"));
  EXPECT_FALSE(kept("next.noalloc_copy", "helper.noalloc_copy"));
  EXPECT_FALSE(kept("imported", "method"));

  EXPECT_FALSE(kept("unchecked", "helper"));
  EXPECT_FALSE(kept("helper", "next"));
  EXPECT_TRUE(kept("next", "method"));
  EXPECT_TRUE(kept("unchecked", "temporary"));
  EXPECT_TRUE(kept("unchecked", "imported"));
}

TEST_F(NoAllocIRTest, MakesAVersionOfAVirtualTargetThatKeepsItsCalls)
{
  // @target (non-noinline) holds its checked body under PONY_ATTR_HELD_CHECKED
  // and snapshots @target.noalloc_unchecked. @noinline_target (user noinline)
  // keeps @noinline_target.noalloc_version. @other doesn't reach @method.
  parse(
    "define void @method(ptr %fn) #0 {\n"
    "  call void %fn() \"pony.recorded_call\"=\"m\"\n"
    "  ret void\n"
    "}\n"
    "define void @helper(ptr %fn) #1 {\n"
    "  call void @method(ptr %fn) \"pony.noalloc\"\n"
    "  ret void\n"
    "}\n"
    "define void @target(ptr %fn) #2 {\n"
    "  call void @method(ptr %fn) \"pony.noalloc\"\n"
    "  call void @helper(ptr %fn)\n"
    "  call void @target(ptr %fn)\n"
    "  ret void\n"
    "}\n"
    "define void @target_attrs(ptr %fn) #6 {\n"
    "  call void @method(ptr %fn) \"pony.noalloc\"\n"
    "  ret void\n"
    "}\n"
    "define void @call_target_attrs(ptr %fn) #0 {\n"
    "  call void @target_attrs(ptr %fn) alwaysinline\n"
    "  ret void\n"
    "}\n"
    "define void @noinline_target(ptr %fn) #5 {\n"
    "  call void @method(ptr %fn) \"pony.noalloc\"\n"
    "  call void @helper(ptr %fn)\n"
    "  ret void\n"
    "}\n"
    "define void @other(ptr %fn) #3 { ret void }\n"
    "define available_externally void @imported(ptr %fn) unnamed_addr #4 {\n"
    "  call void @method(ptr %fn) \"pony.noalloc\"\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { \"pony.virtual_target\"=\"target\" "
      "\"pony.generated\" }\n"
    "attributes #3 = { \"pony.virtual_target\"=\"other\" "
      "\"pony.generated\" }\n"
    "attributes #4 = { \"pony.virtual_target\"=\"imported\" "
      "\"pony.generated\" }\n"
    "attributes #5 = { noinline \"pony.virtual_target\"=\"noinline_target\" "
      "\"pony.generated\" }\n"
    "attributes #6 = { alwaysinline noduplicate noipa "
      "\"pony.virtual_target\"=\"target_attrs\" \"pony.generated\" }\n");
  run<pony::KeepNoAllocCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  EXPECT_EQ(nullptr, module->getFunction("other.noalloc_version"));
  EXPECT_EQ(nullptr, module->getFunction("other.noalloc_unchecked"));
  EXPECT_EQ(nullptr, module->getFunction("imported.noalloc_version"));
  EXPECT_EQ(nullptr, module->getFunction("target.noalloc_version"));

  auto* target = module->getFunction("target");
  ASSERT_NE(nullptr, target);
  EXPECT_TRUE(target->hasFnAttribute(PONY_ATTR_HELD_CHECKED));
  EXPECT_TRUE(target->hasFnAttribute(llvm::Attribute::NoInline));
  EXPECT_TRUE(target->hasFnAttribute(llvm::Attribute::NoDuplicate));
  EXPECT_TRUE(target->hasFnAttribute(llvm::Attribute::NoIPA));
  EXPECT_FALSE(kept("target", "method"));
  EXPECT_FALSE(kept("target", "helper.noalloc_copy"));
  EXPECT_FALSE(kept("target", "target.noalloc_copy"));
  EXPECT_FALSE(kept("helper.noalloc_copy", "method"));

  auto* target_attrs = module->getFunction("target_attrs");
  ASSERT_NE(nullptr, target_attrs);
  EXPECT_EQ("adi",
    target_attrs->getFnAttribute(PONY_ATTR_HELD_CHECKED).getValueAsString());
  EXPECT_FALSE(target_attrs->hasFnAttribute(llvm::Attribute::AlwaysInline));
  EXPECT_TRUE(target_attrs->hasFnAttribute(llvm::Attribute::NoInline));
  EXPECT_TRUE(target_attrs->hasFnAttribute(llvm::Attribute::NoDuplicate));
  EXPECT_TRUE(target_attrs->hasFnAttribute(llvm::Attribute::NoIPA));
  EXPECT_FALSE(kept("call_target_attrs", "target_attrs.noalloc_copy"));

  auto* unchecked = module->getFunction("target.noalloc_unchecked");
  ASSERT_NE(nullptr, unchecked);
  EXPECT_TRUE(unchecked->hasInternalLinkage());
  EXPECT_FALSE(unchecked->hasFnAttribute("pony.virtual_target"));
  EXPECT_NE(nullptr, unchecked->getMetadata(PONY_MD_NOALLOC_UNCHECKED));
  EXPECT_TRUE(kept("target.noalloc_unchecked", "method"));
  EXPECT_FALSE(kept("target.noalloc_unchecked", "target.noalloc_unchecked"));
  EXPECT_TRUE(kept("helper", "method"));

  auto* version = module->getFunction("noinline_target.noalloc_version");
  ASSERT_NE(nullptr, version);
  EXPECT_TRUE(version->hasInternalLinkage());
  EXPECT_FALSE(version->hasFnAttribute("pony.virtual_target"));
  EXPECT_NE(nullptr, version->getMetadata(PONY_MD_NOALLOC_VERSION));
  EXPECT_FALSE(kept("noinline_target.noalloc_version", "method"));
  EXPECT_FALSE(kept("noinline_target.noalloc_version", "helper.noalloc_copy"));
  EXPECT_TRUE(kept("noinline_target", "method"));

  // LTO doesn't delete the unchecked snapshot or version.
  run<llvm::GlobalDCEPass>();
  EXPECT_NE(nullptr, module->getFunction("target.noalloc_unchecked"));
  EXPECT_NE(nullptr, module->getFunction("noinline_target.noalloc_version"));
}

TEST_F(NoAllocIRTest, UsesAVersionOnlyIfItCannotAllocate)
{
  // @method makes a call that can run @target.
  const char* const start =
    "@vtable = constant [1 x ptr] [ptr @target]\n"
    "@llvm.compiler.used = appending global [1 x ptr] [ptr @version], "
      "section \"llvm.metadata\"\n"
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "declare void @elsewhere() #4\n"
    "define void @clean() #2 { ret void }\n"
    "define void @allocates() #3 {\n"
    "  %r = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define internal void @only_version_calls() #5 {\n"
    "  %r = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define void @method(ptr %fn) #0 {\n"
    "  call void %fn() \"pony.recorded_call\"=\"m\"\n"
    "  ret void\n"
    "}\n"
    "define void @unchecked() #6 {\n"
    "  call void @target(ptr null)\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.virtual_target\"=\"target\" "
      "\"pony.generated\" }\n"
    "attributes #2 = { \"pony.virtual_target\"=\"clean\" "
      "\"pony.generated\" }\n"
    "attributes #3 = { \"pony.virtual_target\"=\"allocates\" "
      "\"pony.generated\" }\n"
    "attributes #4 = { \"pony.virtual_target\"=\"elsewhere\" "
      "\"pony.generated\" }\n"
    "attributes #5 = { \"pony.virtual_target\"=\"only_version_calls\" "
      "\"pony.generated\" }\n"
    "attributes #6 = { \"pony.generated\" }\n"
    "!pony.call.targets = !{!0, !1}\n"
    "!0 = !{!\"m\", !\"target\", !\"Target\"}\n"
    "!1 = !{!\"n\", !\"only_version_calls\", !\"Only\"}\n"
    "!2 = !{ptr @target}\n";
  const std::string allocates =
    "  %a = call ptr @pony_alloc_small(ptr null, i32 0)\n";

  struct
  {
    std::string target;
    std::string version;
    bool used;
    bool error;
    const char* visibility;
  } cases[] = {
    {allocates, "", true, false, ""},
    {allocates, "", true, false, "hidden"},
    {allocates, "  call void @clean() \"pony.recorded_call\"=\"n\"\n", true,
      false, ""},
    {allocates, allocates, false, true, ""},
    // The check can't show that these calls don't allocate, and nothing would
    // report it if they do.
    {allocates, "  call void %fn() \"pony.recorded_call\"=\"n\"\n", false,
      true, ""},
    {allocates, "  call void @elsewhere() \"pony.recorded_call\"=\"n\"\n",
      false, true, ""},
    {allocates, "  call void @allocates() \"pony.recorded_call\"=\"n\"\n",
      false, true, ""},
    // The original is good enough. What only the version calls isn't in the
    // program, so there's no record of it.
    {"", "", false, false, ""},
    {"  call void %fn() \"pony.recorded_call\"=\"n\"\n",
      "  call void @only_version_calls() \"pony.recorded_call\"=\"n\"\n", false,
      false, ""}};

  for(auto& c : cases)
  {
    SCOPED_TRACE("target:\n" + c.target + "version:\n" + c.version);
    std::string ir = std::string(start) +
      "define " + c.visibility + " void @target(ptr %fn) #1 {\n" +
      c.target + "  ret void\n}\n"
      "define internal void @version(ptr %fn) #6 !pony.noalloc.version !2 {\n" +
      c.version + "  ret void\n}\n";
    parse(ir.c_str());
    run<pony::NoAllocCheck>();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_TRUE(errors.empty()) << errors[0];

    std::vector<std::string> found = pony::noalloc_errors();

    if(c.error)
    {
      ASSERT_EQ(1u, found.size());
      EXPECT_EQ("function 'method' is marked \\noalloc\\ but performs a heap "
        "allocation in 'Target', which a virtual call can run", found[0]);
    } else {
      EXPECT_TRUE(found.empty()) << found[0];
    }

    // If the version is used, the vtable has it, and the direct call still runs
    // the original.
    auto target = module->getFunction("target");
    EXPECT_TRUE(target->hasExternalLinkage());
    bool hidden = c.visibility[0] != '\0';
    EXPECT_EQ(hidden, target->hasHiddenVisibility());
    EXPECT_EQ(hidden, target->isDSOLocal());
    EXPECT_TRUE(target->hasFnAttribute("pony.virtual_target"));
    EXPECT_EQ(target,
      module->getNamedGlobal("vtable")->getInitializer()->getOperand(0));
    EXPECT_EQ(nullptr, module->getFunction("version"));
    EXPECT_EQ(nullptr, module->getNamedGlobal("llvm.compiler.used"));
    EXPECT_EQ(c.used, module->getFunction("target.direct") != nullptr);
    kept("unchecked", c.used ? "target.direct" : "target");
  }
}

TEST_F(NoAllocIRTest, DirectCallOfAReplacedVirtualTarget)
{
  // LTO found out that the call in @helper runs @target, which allocates. The
  // vtables get the version of @target. The version of @second calls @helper, so
  // the check sees @helper before it replaces @target. That version still
  // reaches the allocation, so it isn't used.
  const char* const start =
    "@vtables = constant [2 x ptr] [ptr @target, ptr @second]\n"
    "@llvm.compiler.used = appending global [2 x ptr] "
      "[ptr @version, ptr @second_version], section \"llvm.metadata\"\n"
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "define void @helper() #1 {\n"
    "  call void @target() \"pony.recorded_call\"=\"m\"\n"
    "  ret void\n"
    "}\n"
    "define void @target() #2 {\n"
    "  %r = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define void @second() #3 {\n"
    "  %r = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define internal void @version() #1 !pony.noalloc.version !1 {\n"
    "  ret void\n"
    "}\n"
    "define internal void @second_version() #1 !pony.noalloc.version !2 {\n"
    "  call void @helper()\n"
    "  ret void\n"
    "}\n"
    "define void @method() #0 {\n"
    "  call void @helper()\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { \"pony.virtual_target\"=\"target\" "
      "\"pony.generated\" }\n"
    "attributes #3 = { \"pony.virtual_target\"=\"second\" "
      "\"pony.generated\" }\n"
    "!pony.call.targets = !{!0}\n"
    "!0 = !{!\"m\", !\"target\", !\"Target\", !\"second\", !\"Second\"}\n"
    "!1 = !{ptr @target}\n"
    "!2 = !{ptr @second}\n";
  parse(start);
  run<pony::NoAllocCheck>();
  EXPECT_NE(nullptr, module->getFunction("target.direct"));
  EXPECT_EQ(nullptr, module->getFunction("second.direct"));

  std::vector<std::string> found = pony::noalloc_errors();
  ASSERT_EQ(1u, found.size());
  EXPECT_EQ("function 'method' is marked \\noalloc\\ but performs a heap "
    "allocation", found[0]);
}

TEST_F(NoAllocIRTest, VersionOfAFunctionThatLTORemoved)
{
  parse(
    "@llvm.compiler.used = appending global [1 x ptr] [ptr @version], "
      "section \"llvm.metadata\"\n"
    "define internal void @target() #0 { ret void }\n"
    "define internal void @version() #1 !pony.noalloc.version !0 {\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.virtual_target\"=\"target\" "
      "\"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "!0 = !{ptr @target}\n");
  run<llvm::GlobalDCEPass>();
  ASSERT_EQ(nullptr, module->getFunction("target"));
  ASSERT_NE(nullptr, module->getFunction("version"));
  run<pony::NoAllocCheck>();
  EXPECT_TRUE(errors.empty());
  EXPECT_TRUE(module->empty());
}

TEST_F(NoAllocIRTest, KeepsUncheckedCallsToImportedMethods)
{
  // @allocates can lose its allocation in its own module, but not here. @method
  // is checked here, with everything that is inlined into it. @helper isn't,
  // because @unchecked can call it too. No indirect call can run @no_address,
  // because this module doesn't have its address.
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "@vtable = private constant [1 x ptr] [ptr @allocates]\n"
    "declare void @unknown() #1\n"
    "define available_externally void @allocates() unnamed_addr #0 {\n"
    "  %r = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @no_address(i64, i64) unnamed_addr #0 {\n"
    "  %r = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @calls_unknown() unnamed_addr #0 {\n"
    "  call void @unknown()\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @harmless() unnamed_addr #0 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @not_marked() unnamed_addr #1 {\n"
    "  %r = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define void @method() #0 {\n"
    "  call void @allocates() #2\n"
    "  call void @calls_unknown() #2\n"
    "  call void @harmless() #2\n"
    "  call void @helper()\n"
    "  ret void\n"
    "}\n"
    "define void @helper() #1 {\n"
    "  call void @allocates() #3\n"
    "  call void @harmless() #3\n"
    "  ret void\n"
    "}\n"
    "define void @indirect(ptr %fn) #1 {\n"
    "  call void %fn()\n"
    "  call void %fn(i32 1)\n"
    "  call void %fn(i64 1, i64 2)\n"
    "  call void %fn() \"pony.virtual_call\"=\"m\" \"no_noalloc\"\n"
    "  call void %fn() \"pony.recorded_call\"=\"m\" \"no_noalloc\"\n"
    "  call void %fn() \"pony.virtual_call\"=\"m\" "
      "\"pony.can_run_noalloc\" \"can_run\"\n"
    "  ret void\n"
    "}\n"
    "define void @unchecked() #1 {\n"
    "  call void @allocates() #2\n"
    "  call void @calls_unknown() #2\n"
    "  call void @harmless() #2\n"
    "  call void @not_marked()\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { \"pony.noalloc\" }\n"
    "attributes #3 = { alwaysinline \"pony.noalloc\" }\n");
  run<pony::KeepNoAllocCalls>();

  auto kept_calls = [&](const char* caller)
  {
    std::set<std::string> kept;

    for(auto& block : *module->getFunction(caller))
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(call->isNoInline())
            kept.insert(call->isIndirectCall() ?
              std::to_string(call->arg_size()) :
              call->getCalledFunction()->getName().str());

    return kept;
  };

  EXPECT_EQ(std::set<std::string>{}, kept_calls("method"));
  EXPECT_EQ((std::set<std::string>{"allocates", "calls_unknown"}),
    kept_calls("unchecked"));
  EXPECT_EQ(std::set<std::string>{"allocates"}, kept_calls("helper"));
  EXPECT_EQ(std::set<std::string>{"0"}, kept_calls("indirect"));

  // Codegen says which virtual calls can run a \noalloc\ method.
  for(auto& block : *module->getFunction("indirect"))
  {
    for(auto& inst : block)
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);

      if((call != nullptr) && call->hasFnAttr("no_noalloc"))
        EXPECT_FALSE(call->isNoInline());

      if((call != nullptr) && call->hasFnAttr("can_run"))
        EXPECT_TRUE(call->isNoInline());
    }
  }

  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
}

TEST_F(NoAllocIRTest, HoldsMethodsThatCanAllocateUntilLTOHasOptimizedThem)
{
  // LLVM merged two equal functions into @marked and @merged. The call between
  // them got the attributes of the function.
  const char* ir =
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "define ptr @marked(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  ret ptr %p\n"
    "}\n"
    "define ptr @merged(ptr %ctx) #0 {\n"
    "  %p = tail call ptr @marked(ptr %ctx) #0\n"
    "  ret ptr %p\n"
    "}\n"
    "define ptr @plain(ptr %ctx) #1 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  ret ptr %p\n"
    "}\n"
    "define ptr @never(ptr %ctx) #2 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  ret ptr %p\n"
    "}\n"
    "define ptr @quiet(ptr %ctx) #0 {\n"
    "  ret ptr %ctx\n"
    "}\n"
    "define void @unchecked(ptr %ctx) #3 {\n"
    "  %a = call ptr @marked(ptr %ctx)\n"
    "  %b = call ptr @merged(ptr %ctx)\n"
    "  %c = call ptr @plain(ptr %ctx)\n"
    "  %d = call ptr @never(ptr %ctx)\n"
    "  %e = call ptr @quiet(ptr %ctx)\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { alwaysinline \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #2 = { noinline \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #3 = { \"pony.generated\" }\n";

  auto called = [&]()
  {
    std::set<std::string> names;

    for(auto& inst : llvm::instructions(module->getFunction("unchecked")))
    {
      if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
        names.insert(call->getCalledFunction()->getName().str());
    }

    return names;
  };

  auto has = [&](const char* name, llvm::Attribute::AttrKind kind)
    { return module->getFunction(name)->hasFnAttribute(kind); };

  // Without the hold, the methods stay as they are.
  parse(ir);
  run(pony::KeepNoAllocCalls());
  EXPECT_TRUE(has("marked", llvm::Attribute::AlwaysInline));
  EXPECT_FALSE(has("plain", llvm::Attribute::NoInline));

  parse(ir);
  run(pony::KeepNoAllocCalls(true));
  EXPECT_TRUE(has("plain", llvm::Attribute::NoInline));
  run(llvm::AlwaysInlinerPass());
  EXPECT_EQ((std::set<std::string>{"marked", "plain", "never"}), called());

  run(llvm::createModuleToPostOrderCGSCCPassAdaptor(
    pony::ReleaseNoAllocFunctions()));
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has("plain", llvm::Attribute::NoInline));
  EXPECT_FALSE(has("plain", llvm::Attribute::AlwaysInline));
  EXPECT_TRUE(has("never", llvm::Attribute::NoInline));

  for(auto& function : *module)
    EXPECT_FALSE(function.hasFnAttribute(PONY_ATTR_HELD_INLINE));

  run(llvm::AlwaysInlinerPass());
  EXPECT_EQ((std::set<std::string>{"pony_alloc_small", "plain", "never"}),
    called());
}

TEST_F(NoAllocIRTest, CallToNoAllocFunctionInAnotherModulePasses)
{
  parse(
    "declare void @other() #0\n"
    "define void @method() #0 {\n"
    "  call void @other()\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" }\n");
  run<pony::NoAllocCheck>();
  EXPECT_TRUE(errors.empty()) << errors[0];
}

TEST_F(NoAllocIRTest, CheckDropsTheFunctionsThatCodegenKept)
{
  parse(
    "@llvm.compiler.used = appending global [3 x ptr] "
      "[ptr @table, ptr @targets, ptr @kept], section \"llvm.metadata\"\n"
    "@table = private constant [1 x ptr] [ptr @method], "
      "!pony.noalloc.methods !0\n"
    "@targets = private constant [1 x ptr] [ptr @target], "
      "!pony.virtual.targets !1\n"
    "define internal void @target() #1 { ret void }\n"
    "@kept = internal global i32 0\n"
    "define internal void @method() #0 {\n"
    "  call void @helper()\n"
    "  ret void\n"
    "}\n"
    "define internal void @helper() #1 { ret void }\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "!0 = !{}\n"
    "!1 = !{!\"m\", !\"target\"}\n");
  run<pony::NoAllocCheck>();
  EXPECT_TRUE(errors.empty());
  EXPECT_EQ(nullptr, module->getFunction("target"));
  EXPECT_EQ(nullptr, module->getNamedGlobal("targets"));
  EXPECT_EQ(nullptr, module->getFunction("method"));
  EXPECT_EQ(nullptr, module->getFunction("helper"));
  EXPECT_EQ(nullptr, module->getNamedGlobal("table"));
  EXPECT_NE(nullptr, module->getNamedGlobal("kept"));
}

TEST_F(NoAllocIRTest, KeepsTargetReachingNoAllocCallsInVersionsAndCallers)
{
  // @inner_run reaches only unversioned @leaf.
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "@job_inst = external constant i8\n"
    "@job_inst2 = external constant i8\n"
    "@vtable = private constant [7 x ptr] "
      "[ptr @target1, ptr @target2, ptr @leaf, ptr @imp_target, "
      "ptr @mid_impl, ptr @rec_target, ptr @clean_target]\n"
    "define void @start(ptr %j, ptr %arg) #0 {\n"
    "  call void %j(ptr %arg) \"pony.recorded_call\"=\"m_job\"\n"
    "  ret void\n"
    "}\n"
    "define void @other_noalloc(ptr %arg, ptr %ctx) #0 {\n"
    "  call void @target2(ptr %arg, ptr %ctx)\n"
    "  ret void\n"
    "}\n"
    "define void @mid_run(ptr %m, ptr %arg) #0 {\n"
    "  call void %m(ptr %arg) \"pony.recorded_call\"=\"m_mid\"\n"
    "  ret void\n"
    "}\n"
    "define void @imp_run(ptr %m, ptr %ctx) #0 {\n"
    "  call void %m(ptr %ctx) \"pony.recorded_call\"=\"m_imp\"\n"
    "  ret void\n"
    "}\n"
    "define void @hop_run(ptr %h, ptr %arg) #0 {\n"
    "  call void %h(ptr @job_inst, ptr %arg) \"pony.recorded_call\"=\"m_hop\"\n"
    "  ret void\n"
    "}\n"
    "define void @rec_run(ptr %r) #0 {\n"
    "  call void %r(ptr @job_inst) \"pony.recorded_call\"=\"m_rec\"\n"
    "  ret void\n"
    "}\n"
    "define void @clean_run(ptr %c, i64 %n) #0 {\n"
    "  call void %c(i64 %n) \"pony.recorded_call\"=\"m_clean\"\n"
    "  ret void\n"
    "}\n"
    "define void @inner_run(ptr %op, i64 %n) #0 {\n"
    "  call void %op(i64 %n) \"pony.recorded_call\"=\"m_leaf\"\n"
    "  ret void\n"
    "}\n"
    "define void @shared_helper(ptr %j, ptr %arg) #1 {\n"
    "  call void @start(ptr %j, ptr %arg) #4\n"
    "  ret void\n"
    "}\n"
    "define void @fwd_helper(ptr %j, ptr %arg) #1 {\n"
    "  call void @start(ptr %j, ptr %arg) #4\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_target(ptr %ctx) unnamed_addr #6 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @inner_run(ptr @job_inst, i64 3) #4\n"
    "  ret void\n"
    "}\n"
    "define void @mid_impl(ptr %j, ptr %arg) #7 {\n"
    "  call void %j(ptr %arg) \"pony.recorded_call\"=\"m_job\"\n"
    "  ret void\n"
    "}\n"
    "define void @rec_helper(ptr %op) #1 {\n"
    "  call void %op(i64 5) \"pony.recorded_call\"=\"m_leaf\"\n"
    "  ret void\n"
    "}\n"
    "define void @clean_helper(i64 %n) #1 {\n"
    "  %done = icmp eq i64 %n, 0\n"
    "  br i1 %done, label %exit, label %more\n"
    "more:\n"
    "  %next = sub i64 %n, 1\n"
    "  call void @clean_helper(i64 %next)\n"
    "  ret void\n"
    "exit:\n"
    "  ret void\n"
    "}\n"
    "define void @rec_target(ptr %op) #8 {\n"
    "  call void @inner_run(ptr @job_inst, i64 4) #4\n"
    "  call void @rec_helper(ptr %op)\n"
    "  ret void\n"
    "}\n"
    "define void @clean_target(i64 %n) #9 {\n"
    "  call void @inner_run(ptr @job_inst, i64 %n) #4\n"
    "  call void @clean_helper(i64 %n)\n"
    "  ret void\n"
    "}\n"
    "define void @target1(ptr %arg, ptr %ctx) #2 {\n"
    "  call void @start(ptr @job_inst, ptr %arg) #4\n"
    "  %fresh = call ptr @alloc_box(ptr %ctx)\n"
    "  call void @start(ptr @job_inst, ptr %fresh) #4\n"
    "  call void @other_noalloc(ptr %arg, ptr %ctx) #4\n"
    "  call void @mid_run(ptr @job_inst, ptr %arg) #4\n"
    "  call void @imp_run(ptr @job_inst, ptr %ctx) #4\n"
    "  call void @shared_helper(ptr @job_inst, ptr %arg)\n"
    "  call void @inner_run(ptr @job_inst, i64 1) #4\n"
    "  ret void\n"
    "}\n"
    "define void @target2(ptr %arg, ptr %ctx) #3 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @start(ptr @job_inst, ptr %arg) #4\n"
    "  call void @inner_run(ptr @job_inst, i64 2) #4\n"
    "  ret void\n"
    "}\n"
    "define void @leaf(i64 %n) #5 {\n"
    "  ret void\n"
    "}\n"
    "define ptr @prim_create(ptr %this) #1 {\n"
    "  ret ptr %this\n"
    "}\n"
    "define ptr @alloc_box(ptr %ctx) #1 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  ret ptr %p\n"
    "}\n"
    "define void @unchecked_caller(ptr %ctx) #1 {\n"
    "  %b = call ptr @alloc_box(ptr %ctx)\n"
    "  call void @foo_param(ptr %b) #4\n"
    "  ret void\n"
    "}\n"
    "define void @start_noinline(ptr %j, ptr %arg) #10 {\n"
    "  call void %j(ptr %arg, ptr null) \"pony.recorded_call\"=\"m_job\"\n"
    "  ret void\n"
    "}\n"
    "define void @foo_const() #0 {\n"
    "  %s = call ptr @prim_create(ptr @job_inst)\n"
    "  call void @start(ptr %s, ptr null) #4\n"
    "  call void @start_noinline(ptr %s, ptr null) \"pony.noalloc\"\n"
    "  call void @hop_run(ptr @mid_impl, ptr null) #4\n"
    "  call void @rec_run(ptr @rec_target) #4\n"
    "  call void @clean_run(ptr @clean_target, i64 7) #4\n"
    "  call void @fwd_helper(ptr @job_inst, ptr null)\n"
    "  ret void\n"
    "}\n"
    "define void @foo_param(ptr %b) #0 {\n"
    "  call void @start(ptr @job_inst, ptr %b) #4\n"
    "  call void @shared_helper(ptr @job_inst, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @foo_select(i1 %cond) #0 {\n"
    "  %j = select i1 %cond, ptr @job_inst, ptr @job_inst2\n"
    "  call void @start(ptr %j, ptr null) #4\n"
    "  ret void\n"
    "}\n"
    "define void @foo_box(ptr %ctx) #0 {\n"
    "  %b = call ptr @alloc_box(ptr %ctx)\n"
    "  call void @start(ptr @job_inst, ptr %b) #4\n"
    "  call void @shared_helper(ptr @job_inst, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { \"pony.virtual_target\"=\"target1\" "
      "\"pony.generated\" }\n"
    "attributes #3 = { \"pony.virtual_target\"=\"target2\" "
      "\"pony.generated\" }\n"
    "attributes #4 = { alwaysinline \"pony.noalloc\" }\n"
    "attributes #5 = { \"pony.virtual_target\"=\"leaf\" "
      "\"pony.generated\" }\n"
    "attributes #6 = { \"pony.virtual_target\"=\"imp_target\" "
      "\"pony.generated\" }\n"
    "attributes #7 = { \"pony.virtual_target\"=\"mid_impl\" "
      "\"pony.generated\" }\n"
    "attributes #8 = { \"pony.virtual_target\"=\"rec_target\" "
      "\"pony.generated\" }\n"
    "attributes #9 = { \"pony.virtual_target\"=\"clean_target\" "
      "\"pony.generated\" }\n"
    "attributes #10 = { noinline \"pony.noalloc\" \"pony.generated\" }\n"
    "!pony.call.targets = !{!0, !1, !2, !3, !4, !5, !6, !7}\n"
    "!0 = !{!\"m_job\", !\"other\", !\"Other\"}\n"
    "!1 = !{!\"m_job\", !\"target1\", !\"Target1\"}\n"
    "!2 = !{!\"m_mid\", !\"target2\", !\"Target2\"}\n"
    "!3 = !{!\"m_leaf\", !\"leaf\", !\"Leaf\"}\n"
    "!4 = !{!\"m_imp\", !\"imp_target\", !\"ImpTarget\"}\n"
    "!5 = !{!\"m_hop\", !\"mid_impl\", !\"MidImpl\"}\n"
    "!6 = !{!\"m_rec\", !\"rec_target\", !\"RecTarget\"}\n"
    "!7 = !{!\"m_clean\", !\"clean_target\", !\"CleanTarget\"}\n");
  run<pony::KeepNoAllocCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  auto kept_calls = [&](const char* caller)
  {
    std::multiset<std::string> kept;
    llvm::Function* fn = module->getFunction(caller);
    EXPECT_NE(nullptr, fn) << caller;
    if(fn == nullptr)
      return kept;

    for(auto& block : *fn)
    {
      for(auto& inst : block)
      {
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
        {
          if(call->isNoInline())
          {
            llvm::Function* callee = call->getCalledFunction();
            kept.insert(callee != nullptr ? callee->getName().str() :
              "<indirect>");
          }
        }
      }
    }

    return kept;
  };

  auto has_call_to = [&](const char* caller, const char* target_name)
  {
    llvm::Function* fn = module->getFunction(caller);
    if(fn == nullptr)
      return false;

    for(auto& block : *fn)
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(auto* callee = call->getCalledFunction())
            if(callee->getName() == target_name)
              return true;

    return false;
  };

  auto calls_to = [&](const char* caller, const char* callee_name)
  {
    std::vector<llvm::CallBase*> found;
    llvm::Function* fn = module->getFunction(caller);
    EXPECT_NE(nullptr, fn) << caller;
    if(fn == nullptr)
      return found;

    for(auto& block : *fn)
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          if(auto* callee = call->getCalledFunction())
            if(callee->getName() == callee_name)
              found.push_back(call);

    return found;
  };

  EXPECT_EQ((std::multiset<std::string>{
    "imp_run", "mid_run", "other_noalloc", "start"}),
    kept_calls("target1"));
  auto t1_starts = calls_to("target1", "start");
  ASSERT_EQ(2u, t1_starts.size());
  EXPECT_TRUE(t1_starts[0]->isNoInline());
  EXPECT_TRUE(t1_starts[0]->hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE));
  EXPECT_FALSE(t1_starts[1]->isNoInline());
  EXPECT_NE(nullptr, module->getFunction("target1.noalloc_unchecked"));

  EXPECT_EQ((std::multiset<std::string>{"start"}),
    kept_calls("target2"));
  EXPECT_NE(nullptr, module->getFunction("target2.noalloc_unchecked"));

  EXPECT_TRUE(has_call_to("target1", "shared_helper.noalloc_copy"));
  EXPECT_TRUE(has_call_to("foo_param", "shared_helper.noalloc_copy"));
  EXPECT_TRUE(has_call_to("foo_box", "shared_helper.noalloc_alloc_copy"));
  EXPECT_TRUE(has_call_to("foo_const", "fwd_helper.noalloc_copy"));

  EXPECT_EQ((std::multiset<std::string>{"start"}),
    kept_calls("shared_helper.noalloc_copy"));
  EXPECT_EQ(std::multiset<std::string>{},
    kept_calls("shared_helper.noalloc_alloc_copy"));
  EXPECT_EQ((std::multiset<std::string>{"start"}),
    kept_calls("fwd_helper.noalloc_copy"));

  EXPECT_EQ((std::multiset<std::string>{"hop_run", "rec_run", "start",
    "start_noinline"}),
    kept_calls("foo_const"));
  auto sn_calls = calls_to("foo_const", "start_noinline");
  ASSERT_EQ(1u, sn_calls.size());
  EXPECT_FALSE(sn_calls[0]->hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE));
  EXPECT_EQ((std::multiset<std::string>{"start"}), kept_calls("foo_param"));
  EXPECT_EQ((std::multiset<std::string>{"start"}), kept_calls("foo_select"));
  EXPECT_EQ(std::multiset<std::string>{}, kept_calls("foo_box"));

  // Acyclic case: @target does not call @start.
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "@job_inst = external constant i8\n"
    "@vtable = private constant [2 x ptr] [ptr @target, ptr @leaf]\n"
    "define void @start(ptr %j, ptr %arg) #0 {\n"
    "  call void %j(ptr %arg) \"pony.recorded_call\"=\"m_job\"\n"
    "  ret void\n"
    "}\n"
    "define void @inner_run(ptr %op) #0 {\n"
    "  call void %op() \"pony.recorded_call\"=\"m_leaf\"\n"
    "  ret void\n"
    "}\n"
    "define void @target(ptr %ctx) #2 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @inner_run(ptr @job_inst) #4\n"
    "  ret void\n"
    "}\n"
    "define void @leaf() #5 { ret void }\n"
    "define void @foo(ptr %ctx) #0 {\n"
    "  call void @start(ptr @job_inst, ptr null) #4\n"
    "  %b = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @start(ptr @job_inst, ptr %b) #4\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #2 = { \"pony.virtual_target\"=\"target\" "
      "\"pony.generated\" }\n"
    "attributes #4 = { alwaysinline \"pony.noalloc\" }\n"
    "attributes #5 = { \"pony.virtual_target\"=\"leaf\" "
      "\"pony.generated\" }\n"
    "!pony.call.targets = !{!0, !1}\n"
    "!0 = !{!\"m_job\", !\"target\", !\"Target\"}\n"
    "!1 = !{!\"m_leaf\", !\"leaf\", !\"Leaf\"}\n");
  run<pony::KeepNoAllocCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  auto foo_starts = calls_to("foo", "start");
  ASSERT_EQ(2u, foo_starts.size());
  EXPECT_TRUE(foo_starts[0]->isNoInline());
  EXPECT_TRUE(foo_starts[0]->hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE));
  EXPECT_FALSE(foo_starts[1]->isNoInline());
  EXPECT_EQ(std::multiset<std::string>{}, kept_calls("target"));
  EXPECT_NE(nullptr, module->getFunction("target.noalloc_unchecked"));

  // Multi-pass upgrade: @early_noalloc binds to @inner_helper.noalloc_copy on
  // pass 1, then upgrades to @inner_helper.noalloc_alloc_copy after
  // @outer_helper is cloned into checked.
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "@job_inst = external constant i8\n"
    "@vtable = private constant [1 x ptr] [ptr @target]\n"
    "define void @start(ptr %j, ptr %arg) #0 {\n"
    "  call void %j(ptr %arg) \"pony.recorded_call\"=\"m_job\"\n"
    "  ret void\n"
    "}\n"
    "define void @target(ptr %ctx) #2 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @start(ptr @job_inst, ptr %p) #4\n"
    "  ret void\n"
    "}\n"
    "define void @inner_helper(ptr %j, ptr %p) #1 {\n"
    "  call void @start(ptr %j, ptr %p) #4\n"
    "  ret void\n"
    "}\n"
    "define void @early_noalloc(ptr %p) #0 {\n"
    "  call void @inner_helper(ptr @job_inst, ptr %p)\n"
    "  ret void\n"
    "}\n"
    "define void @clean_caller(ptr %p) #0 {\n"
    "  call void @inner_helper(ptr @job_inst, ptr %p)\n"
    "  ret void\n"
    "}\n"
    "define void @outer_helper(ptr %ctx) #1 {\n"
    "  %b = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @early_noalloc(ptr %b) #4\n"
    "  ret void\n"
    "}\n"
    "define void @late_noalloc(ptr %ctx) #0 {\n"
    "  call void @outer_helper(ptr %ctx)\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { \"pony.virtual_target\"=\"target\" "
      "\"pony.generated\" }\n"
    "attributes #4 = { alwaysinline \"pony.noalloc\" }\n"
    "!pony.call.targets = !{!0}\n"
    "!0 = !{!\"m_job\", !\"target\", !\"Target\"}\n");
  run<pony::KeepNoAllocCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(has_call_to("early_noalloc", "inner_helper.noalloc_alloc_copy"));
  EXPECT_TRUE(has_call_to("clean_caller", "inner_helper.noalloc_copy"));
  EXPECT_EQ(std::multiset<std::string>{},
    kept_calls("inner_helper.noalloc_alloc_copy"));
  EXPECT_EQ((std::multiset<std::string>{"start"}),
    kept_calls("inner_helper.noalloc_copy"));
}

TEST_F(NoAllocIRTest, KeepsTargetReachingNoAllocIndirectCalls)
{
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "@job_inst = external constant i8\n"
    "@vtable = private constant [5 x ptr] "
      "[ptr @start, ptr @target, ptr @indirect_start, ptr @indirect_clean, "
      "ptr @indirect_from_helper]\n"
    "define void @start(ptr %j, ptr %arg) #0 {\n"
    "  call void %j(ptr %arg) \"pony.recorded_call\"=\"m_job\"\n"
    "  ret void\n"
    "}\n"
    "define void @indirect_start(ptr %j, ptr %arg) #0 {\n"
    "  call void @start(ptr %j, ptr %arg) #3\n"
    "  ret void\n"
    "}\n"
    "define void @indirect_clean(ptr %j, ptr %arg, i64 %tag) #0 {\n"
    "  call void @start(ptr %j, ptr %arg) #3\n"
    "  ret void\n"
    "}\n"
    "define void @indirect_from_helper(ptr %j, ptr %arg, i32 %tag) #0 {\n"
    "  call void @start(ptr %j, ptr %arg) #3\n"
    "  ret void\n"
    "}\n"
    "define void @indirect_helper(ptr %fn_h, ptr %ctx) #1 {\n"
    "  %b = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void %fn_h(ptr @job_inst, ptr %b, i32 1) "
      "\"pony.can_run_noalloc\"\n"
    "  ret void\n"
    "}\n"
    "define void @unchecked_indirect(ptr %fn3, ptr %ctx) #1 {\n"
    "  %b = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void %fn3(ptr @job_inst, ptr %b, i64 1) "
      "\"pony.can_run_noalloc\"\n"
    "  ret void\n"
    "}\n"
    "define void @indirect_wrapper(ptr %fn, ptr %j, ptr %arg) #0 {\n"
    "  call void %fn(ptr %j, ptr %arg) \"pony.can_run_noalloc\"\n"
    "  ret void\n"
    "}\n"
    "define void @target(ptr %fn, ptr %arg, ptr %ctx) #2 {\n"
    "  call void @indirect_wrapper(ptr %fn, ptr @job_inst, ptr %arg) #3\n"
    "  call void %fn(ptr @job_inst, ptr %arg) \"pony.can_run_noalloc\"\n"
    "  %b = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void %fn(ptr @job_inst, ptr %b) \"pony.can_run_noalloc\"\n"
    "  ret void\n"
    "}\n"
    "define void @foo(ptr %fn, ptr %fn3, ptr %fn_h, ptr %ctx) #0 {\n"
    "  call void %fn(ptr @job_inst, ptr null) \"pony.can_run_noalloc\"\n"
    "  call void %fn3(ptr @job_inst, ptr null, i64 1) "
      "\"pony.can_run_noalloc\"\n"
    "  call void @indirect_helper(ptr %fn_h, ptr %ctx)\n"
    "  %b = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void %fn(ptr @job_inst, ptr %b) \"pony.can_run_noalloc\"\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { \"pony.virtual_target\"=\"target\" "
      "\"pony.generated\" }\n"
    "attributes #3 = { alwaysinline \"pony.noalloc\" }\n"
    "!pony.call.targets = !{!0}\n"
    "!0 = !{!\"m_job\", !\"target\", !\"Target\"}\n");
  run<pony::KeepNoAllocCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  auto calls_in = [&](const char* caller)
  {
    std::vector<llvm::CallBase*> calls;
    llvm::Function* fn = module->getFunction(caller);
    EXPECT_NE(nullptr, fn) << caller;
    if(fn == nullptr)
      return calls;

    for(auto& block : *fn)
      for(auto& inst : block)
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
          calls.push_back(call);

    return calls;
  };

  auto tv_calls = calls_in("target");
  ASSERT_EQ(4u, tv_calls.size());
  EXPECT_TRUE(tv_calls[0]->isNoInline());
  EXPECT_TRUE(tv_calls[0]->hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE));
  EXPECT_TRUE(tv_calls[1]->isNoInline());
  EXPECT_TRUE(tv_calls[1]->hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE));
  EXPECT_FALSE(tv_calls[2]->isNoInline());
  EXPECT_FALSE(tv_calls[3]->isNoInline());
  EXPECT_NE(nullptr, module->getFunction("target.noalloc_unchecked"));

  auto foo_calls = calls_in("foo");
  ASSERT_EQ(5u, foo_calls.size());
  EXPECT_TRUE(foo_calls[0]->isNoInline());
  EXPECT_TRUE(foo_calls[1]->isNoInline());
  EXPECT_FALSE(foo_calls[2]->isNoInline());
  EXPECT_FALSE(foo_calls[3]->isNoInline());
  EXPECT_FALSE(foo_calls[4]->isNoInline());

  auto wrapper_calls = calls_in("indirect_wrapper");
  ASSERT_EQ(1u, wrapper_calls.size());
  EXPECT_TRUE(wrapper_calls[0]->isNoInline());

  auto dirty_indirect = calls_in("indirect_start");
  ASSERT_EQ(1u, dirty_indirect.size());
  EXPECT_FALSE(dirty_indirect[0]->isNoInline());

  auto clean_indirect = calls_in("indirect_clean");
  ASSERT_EQ(1u, clean_indirect.size());
  EXPECT_TRUE(clean_indirect[0]->isNoInline());

  auto from_helper = calls_in("indirect_from_helper");
  ASSERT_EQ(1u, from_helper.size());
  EXPECT_FALSE(from_helper[0]->isNoInline());
}

TEST_F(NoAllocIRTest, LocalAllocationFlowForTargetReachingCalls)
{
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "declare ptr @ext_ptr()\n"
    "declare void @escape_ptr(ptr)\n"
    "declare void @llvm.lifetime.start.p0(i64 immarg, ptr nocapture)\n"
    "declare void @llvm.lifetime.end.p0(i64 immarg, ptr nocapture)\n"
    "@job_inst = external constant i8\n"
    "@vtable = private constant [1 x ptr] [ptr @target]\n"
    "define void @start_ptr(ptr %p) #0 {\n"
    "  call void %p() \"pony.recorded_call\"=\"m_job\"\n"
    "  ret void\n"
    "}\n"
    "define void @start_struct({ptr, i64} %s) #0 {\n"
    "  %p = extractvalue {ptr, i64} %s, 0\n"
    "  call void %p() \"pony.recorded_call\"=\"m_job\"\n"
    "  ret void\n"
    "}\n"
    "define void @start_scalars({i64, i64} %s) #0 {\n"
    "  call void @start_ptr(ptr @job_inst) #3\n"
    "  ret void\n"
    "}\n"
    "define void @start_arr([2 x ptr] %a) #0 {\n"
    "  call void @start_ptr(ptr @job_inst) #3\n"
    "  ret void\n"
    "}\n"
    "define void @start_vec(<2 x ptr> %v) #0 {\n"
    "  call void @start_ptr(ptr @job_inst) #3\n"
    "  ret void\n"
    "}\n"
    "define void @target(ptr %ctx) #2 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @start_ptr(ptr @job_inst) #3\n"
    "  ret void\n"
    "}\n"
    "define ptr @clean_with_scalar(ptr %p, i64 %n) #1 { ret ptr %p }\n"
    "define ptr @rec_fn(ptr %p) #1 {\n"
    "  call void %p() \"pony.recorded_call\"=\"m_other\"\n"
    "  ret ptr %p\n"
    "}\n"
    "define void @test_clean(i1 %cond, i64 %n, ptr %arg, [2 x ptr] %a) #0 {\n"
    "entry:\n"
    "  %slot = alloca ptr\n"
    "  store ptr @job_inst, ptr %slot\n"
    "  %loaded_slot = load ptr, ptr %slot\n"
    "  call void @start_ptr(ptr %loaded_slot) #3\n"
    "  %sslot = alloca {ptr, i64}\n"
    "  call void @llvm.lifetime.start.p0(i64 16, ptr %sslot)\n"
    "  %sfield = getelementptr {ptr, i64}, ptr %sslot, i32 0, i32 0\n"
    "  store ptr @job_inst, ptr %sfield\n"
    "  %sloaded = load ptr, ptr %sfield\n"
    "  call void @llvm.lifetime.end.p0(i64 16, ptr %sslot)\n"
    "  call void @start_ptr(ptr %sloaded) #3\n"
    "  %field = getelementptr i8, ptr %arg, i64 8\n"
    "  %loaded_field = load ptr, ptr %field\n"
    "  call void @start_ptr(ptr %loaded_field) #3\n"
    "  %c = call ptr @clean_with_scalar(ptr @job_inst, i64 %n)\n"
    "  call void @start_ptr(ptr %c) #3\n"
    "  %st0 = insertvalue {ptr, i64} zeroinitializer, ptr @job_inst, 0\n"
    "  %st1 = insertvalue {ptr, i64} %st0, i64 %n, 1\n"
    "  call void @start_struct({ptr, i64} %st1) #3\n"
    "  %ext_p = extractvalue {ptr, i64} %st1, 0\n"
    "  call void @start_ptr(ptr %ext_p) #3\n"
    "  %sc0 = insertvalue {i64, i64} zeroinitializer, i64 %n, 0\n"
    "  call void @start_scalars({i64, i64} %sc0) #3\n"
    "  call void @start_arr([2 x ptr] %a) #3\n"
    "  %cast_p = bitcast ptr %arg to ptr\n"
    "  call void @start_ptr(ptr %cast_p) #3\n"
    "  %frz_p = freeze ptr %arg\n"
    "  call void @start_ptr(ptr %frz_p) #3\n"
    "  %vc = insertelement <2 x ptr> zeroinitializer, ptr %arg, i32 0\n"
    "  %ec = extractelement <2 x ptr> %vc, i32 0\n"
    "  call void @start_ptr(ptr %ec) #3\n"
    "  %shc = shufflevector <2 x ptr> %vc, <2 x ptr> zeroinitializer, "
      "<2 x i32> <i32 0, i32 2>\n"
    "  call void @start_vec(<2 x ptr> %shc) #3\n"
    "  br label %loop\n"
    "loop:\n"
    "  %p = phi ptr [ @job_inst, %entry ], [ %p, %loop ]\n"
    "  call void @start_ptr(ptr %p) #3\n"
    "  br i1 %cond, label %loop, label %exit\n"
    "exit:\n"
    "  ret void\n"
    "}\n"
    "define void @test_dirty(i1 %cond, ptr %ctx) #0 {\n"
    "entry:\n"
    "  %box = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  %slot = alloca ptr\n"
    "  store ptr %box, ptr %slot\n"
    "  %loaded = load ptr, ptr %slot\n"
    "  call void @start_ptr(ptr %loaded) #3\n"
    "  %sslot = alloca {ptr, i64}\n"
    "  %sfield = getelementptr {ptr, i64}, ptr %sslot, i32 0, i32 0\n"
    "  store ptr %box, ptr %sfield\n"
    "  %sloaded = load ptr, ptr %sfield\n"
    "  call void @start_ptr(ptr %sloaded) #3\n"
    "  %esc = alloca ptr\n"
    "  store ptr @job_inst, ptr %esc\n"
    "  call void @escape_ptr(ptr %esc)\n"
    "  %esc_loaded = load ptr, ptr %esc\n"
    "  call void @start_ptr(ptr %esc_loaded) #3\n"
    "  %self_esc = alloca ptr\n"
    "  %other_slot = alloca ptr\n"
    "  store ptr @job_inst, ptr %self_esc\n"
    "  store ptr %self_esc, ptr %other_slot\n"
    "  %self_loaded = load ptr, ptr %self_esc\n"
    "  call void @start_ptr(ptr %self_loaded) #3\n"
    "  %self_loop = alloca ptr\n"
    "  store ptr %self_loop, ptr %self_loop\n"
    "  %self_loop_loaded = load ptr, ptr %self_loop\n"
    "  call void @start_ptr(ptr %self_loop_loaded) #3\n"
    "  %box_i = ptrtoint ptr %box to i64\n"
    "  %box_p = inttoptr i64 %box_i to ptr\n"
    "  call void @start_ptr(ptr %box_p) #3\n"
    "  %iv = insertelement <2 x i64> zeroinitializer, i64 %box_i, i32 0\n"
    "  %pv = inttoptr <2 x i64> %iv to <2 x ptr>\n"
    "  call void @start_vec(<2 x ptr> %pv) #3\n"
    "  %sel = select i1 %cond, ptr @job_inst, ptr %box\n"
    "  call void @start_ptr(ptr %sel) #3\n"
    "  %c = call ptr @clean_with_scalar(ptr %box, i64 1)\n"
    "  call void @start_ptr(ptr %c) #3\n"
    "  %r = call ptr @rec_fn(ptr @job_inst)\n"
    "  call void @start_ptr(ptr %r) #3\n"
    "  %e = call ptr @ext_ptr()\n"
    "  call void @start_ptr(ptr %e) #3\n"
    "  %st = insertvalue {ptr, i64} zeroinitializer, ptr %box, 0\n"
    "  call void @start_struct({ptr, i64} %st) #3\n"
    "  %st_agg = insertvalue {ptr, i64} %st, i64 7, 1\n"
    "  call void @start_struct({ptr, i64} %st_agg) #3\n"
    "  %ext_d = extractvalue {ptr, i64} %st, 0\n"
    "  call void @start_ptr(ptr %ext_d) #3\n"
    "  %arr_d = insertvalue [2 x ptr] zeroinitializer, ptr %box, 0\n"
    "  call void @start_arr([2 x ptr] %arr_d) #3\n"
    "  %v = insertelement <2 x ptr> zeroinitializer, ptr %box, i32 0\n"
    "  call void @start_vec(<2 x ptr> %v) #3\n"
    "  %ed = extractelement <2 x ptr> %v, i32 0\n"
    "  call void @start_ptr(ptr %ed) #3\n"
    "  %shd = shufflevector <2 x ptr> zeroinitializer, <2 x ptr> %v, "
      "<2 x i32> <i32 0, i32 2>\n"
    "  call void @start_vec(<2 x ptr> %shd) #3\n"
    "  %cast_d = bitcast ptr %box to ptr\n"
    "  call void @start_ptr(ptr %cast_d) #3\n"
    "  %frz_d = freeze ptr %box\n"
    "  call void @start_ptr(ptr %frz_d) #3\n"
    "  br label %loop\n"
    "loop:\n"
    "  %p = phi ptr [ %box, %entry ], [ %p, %loop ]\n"
    "  call void @start_ptr(ptr %p) #3\n"
    "  br i1 %cond, label %loop, label %exit\n"
    "exit:\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { \"pony.virtual_target\"=\"target\" "
      "\"pony.generated\" }\n"
    "attributes #3 = { alwaysinline \"pony.noalloc\" }\n"
    "!pony.call.targets = !{!0}\n"
    "!0 = !{!\"m_job\", !\"target\", !\"Target\"}\n");
  run<pony::KeepNoAllocCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  auto check_all_start_calls = [&](const char* caller, bool expect_noinline,
    unsigned expected_count)
  {
    unsigned count = 0;
    llvm::Function* fn = module->getFunction(caller);
    ASSERT_NE(nullptr, fn) << caller;
    for(auto& block : *fn)
    {
      for(auto& inst : block)
      {
        if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
        {
          if(auto* callee = call->getCalledFunction())
          {
            if(callee->getName().starts_with("start_"))
            {
              count++;
              EXPECT_EQ(expect_noinline, call->isNoInline())
                << caller << " call #" << count << " to "
                << callee->getName().str();
            }
          }
        }
      }
    }
    EXPECT_EQ(expected_count, count) << caller;
  };

  check_all_start_calls("test_clean", true, 13u);
  check_all_start_calls("test_dirty", false, 21u);
}

TEST_F(NoAllocIRTest, ImportedVirtualTargetLocalizedOrDetached)
{
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "$imp_on_the_way = comdat any\n"
    "$imp_clean_on_the_way = comdat any\n"
    "$imp_rec_on_the_way = comdat any\n"
    "$imp_vt_direct = comdat any\n"
    "$imp_self_rec = comdat any\n"
    "$imp_user_noinline = comdat any\n"
    "$imp_user_noinline_direct = comdat any\n"
    "@vtable = private constant [10 x ptr] "
      "[ptr @imp_indirect, ptr @imp_on_the_way, ptr @imp_ffi, "
      "ptr @imp_vt_direct, ptr @local_target, ptr @imp_clean_on_the_way, "
      "ptr @imp_self_rec, ptr @imp_rec_on_the_way, ptr @imp_user_noinline, "
      "ptr @imp_user_noinline_direct]\n"
    "define available_externally void @imp_noalloc(ptr %f) unnamed_addr #0 {\n"
    "  call void %f() \"pony.recorded_call\"=\"m\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_indirect() unnamed_addr #2 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_direct() unnamed_addr #3 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_on_the_way(ptr %f, ptr %ctx) "
      "unnamed_addr #4 comdat !custom !0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @imp_noalloc(ptr %f) #5\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_clean_on_the_way() "
      "unnamed_addr #9 comdat {\n"
    "  call void @imp_noalloc(ptr null) #5\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_rec_on_the_way(ptr %f) "
      "unnamed_addr #11 comdat {\n"
    "  call void @imp_noalloc(ptr %f) #5\n"
    "  call void %f() \"pony.recorded_call\"=\"m\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_helper(ptr %f) unnamed_addr #1 {\n"
    "  call void @imp_noalloc(ptr %f) #5\n"
    "  ret void\n"
    "}\n"
    "define available_externally dso_local hidden void "
      "@imp_vt_direct(ptr %f, ptr %ctx) unnamed_addr #7 comdat {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @imp_noalloc(ptr %f) #5\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_self_rec(ptr %f, ptr %ctx) "
      "unnamed_addr #10 comdat {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @imp_noalloc(ptr %f) #5\n"
    "  call void @imp_self_rec(ptr %f, ptr %ctx)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_user_noinline(ptr %f, ptr %ctx) "
      "unnamed_addr #12 comdat !custom !0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @imp_noalloc(ptr %f) #5\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_user_noinline_direct("
      "ptr %f, ptr %ctx) unnamed_addr #13 comdat {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @imp_noalloc(ptr %f) #5\n"
    "  ret void\n"
    "}\n"
    "define void @unchecked_noinline_caller(ptr %f, ptr %ctx) #1 {\n"
    "  call void @imp_user_noinline_direct(ptr %f, ptr %ctx)\n"
    "  ret void\n"
    "}\n"
    "define void @local_target(ptr %f, ptr %ctx) #8 {\n"
    "  call void @imp_helper(ptr %f)\n"
    "  call void @imp_vt_direct(ptr %f, ptr %ctx)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_ffi() unnamed_addr #6 {\n"
    "  ret void\n"
    "}\n"
    "define void @method(ptr %f, ptr %ctx) #0 {\n"
    "  call void @imp_noalloc(ptr %f) #5\n"
    "  call void @imp_direct() \"pony.recorded_call\"=\"m\"\n"
    "  call void @imp_on_the_way(ptr %f, ptr %ctx)\n"
    "  call void @imp_user_noinline_direct(ptr %f, ptr %ctx)\n"
    "  call void @imp_ffi()\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { \"pony.virtual_target\"=\"imp_indirect\" "
      "\"pony.generated\" }\n"
    "attributes #3 = { \"pony.virtual_target\"=\"imp_direct\" "
      "\"pony.generated\" }\n"
    "attributes #4 = { \"pony.virtual_target\"=\"imp_on_the_way\" "
      "\"pony.generated\" }\n"
    "attributes #5 = { \"pony.noalloc\" }\n"
    "attributes #6 = { noinline \"pony.needs_ffi\" \"pony.generated\" }\n"
    "attributes #7 = { \"pony.virtual_target\"=\"imp_vt_direct\" "
      "\"pony.generated\" }\n"
    "attributes #8 = { \"pony.virtual_target\"=\"local_target\" "
      "\"pony.generated\" }\n"
    "attributes #9 = { \"pony.virtual_target\"=\"imp_clean_on_the_way\" "
      "\"pony.generated\" }\n"
    "attributes #10 = { \"pony.virtual_target\"=\"imp_self_rec\" "
      "\"pony.generated\" }\n"
    "attributes #11 = { \"pony.virtual_target\"=\"imp_rec_on_the_way\" "
      "\"pony.generated\" }\n"
    "attributes #12 = { noinline \"pony.virtual_target\"=\"imp_user_noinline\" "
      "\"pony.generated\" }\n"
    "attributes #13 = { noinline "
      "\"pony.virtual_target\"=\"imp_user_noinline_direct\" "
      "\"pony.generated\" }\n"
    "!0 = !{!\"tag\"}\n");
  run<pony::KeepNoAllocCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  auto* imp_indirect = module->getFunction("imp_indirect");
  ASSERT_NE(nullptr, imp_indirect);
  EXPECT_TRUE(imp_indirect->hasInternalLinkage());
  EXPECT_FALSE(imp_indirect->hasFnAttribute("pony.virtual_target"));

  auto* imp_direct = module->getFunction("imp_direct");
  ASSERT_NE(nullptr, imp_direct);
  EXPECT_TRUE(imp_direct->hasInternalLinkage());
  EXPECT_FALSE(imp_direct->hasFnAttribute("pony.virtual_target"));

  // Non-noinline imported targets on the way are held with
  // PONY_ATTR_HELD_CHECKED + NoInline + NoDuplicate + NoIPA so CGSCC can inline
  // them into checked code without leaking into unchecked callers.
  auto* imp_on_the_way = module->getFunction("imp_on_the_way");
  ASSERT_NE(nullptr, imp_on_the_way);
  EXPECT_TRUE(imp_on_the_way->hasAvailableExternallyLinkage());
  EXPECT_FALSE(imp_on_the_way->isDeclaration());
  EXPECT_TRUE(imp_on_the_way->hasFnAttribute(PONY_ATTR_HELD_CHECKED));
  EXPECT_TRUE(imp_on_the_way->hasFnAttribute(llvm::Attribute::NoInline));
  EXPECT_TRUE(imp_on_the_way->hasFnAttribute(llvm::Attribute::NoDuplicate));
  EXPECT_TRUE(imp_on_the_way->hasFnAttribute(llvm::Attribute::NoIPA));

  auto* imp_copy = module->getFunction("imp_on_the_way.noalloc_copy");
  ASSERT_NE(nullptr, imp_copy);
  EXPECT_FALSE(imp_copy->isDeclaration());
  EXPECT_TRUE(imp_copy->hasFnAttribute(PONY_ATTR_CHECKED_ONLY));
  EXPECT_FALSE(imp_copy->hasFnAttribute(PONY_ATTR_HELD_CHECKED));
  EXPECT_FALSE(imp_copy->hasFnAttribute(llvm::Attribute::NoInline));

  bool method_calls_copy = false;
  for(auto& block : *module->getFunction("method"))
    for(auto& inst : block)
      if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
        if(call->getCalledFunction() == imp_copy)
          method_calls_copy = true;
  EXPECT_TRUE(method_calls_copy);

  for(auto& block : *imp_copy)
    for(auto& inst : block)
      if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
        EXPECT_FALSE(call->isNoInline());

  // User-noinline imported target is detached and gets a checked-only copy.
  auto* imp_user_noinline = module->getFunction("imp_user_noinline");
  ASSERT_NE(nullptr, imp_user_noinline);
  EXPECT_TRUE(imp_user_noinline->isDeclaration());
  EXPECT_TRUE(imp_user_noinline->hasExternalLinkage());
  EXPECT_EQ(nullptr, imp_user_noinline->getComdat());
  EXPECT_EQ(nullptr, imp_user_noinline->getMetadata("custom"));

  auto* imp_on_the_way_fallback =
    module->getFunction("imp_on_the_way.noalloc_checked_copy");
  ASSERT_NE(nullptr, imp_on_the_way_fallback);
  EXPECT_TRUE(imp_on_the_way_fallback->hasInternalLinkage());
  EXPECT_TRUE(imp_on_the_way_fallback->hasFnAttribute(PONY_ATTR_CHECKED_ONLY));

  auto* imp_user_copy =
    module->getFunction("imp_user_noinline.noalloc_checked_copy");
  ASSERT_NE(nullptr, imp_user_copy);
  EXPECT_TRUE(imp_user_copy->hasInternalLinkage());
  EXPECT_TRUE(imp_user_copy->hasFnAttribute(PONY_ATTR_CHECKED_ONLY));
  EXPECT_NE(nullptr, imp_user_copy->getMetadata(PONY_MD_NOALLOC_CHECKED_COPY));

  // User-noinline imported target with direct callers splits into a fresh
  // external declaration and .noalloc_direct for unchecked callers, while
  // rebinding .noalloc_checked_copy's metadata to the fresh declaration.
  auto* imp_und_decl = module->getFunction("imp_user_noinline_direct");
  ASSERT_NE(nullptr, imp_und_decl);
  EXPECT_TRUE(imp_und_decl->isDeclaration());
  EXPECT_TRUE(imp_und_decl->hasExternalLinkage());
  EXPECT_EQ(imp_und_decl,
    module->getNamedGlobal("vtable")->getInitializer()->getOperand(9));

  auto* imp_und_direct =
    module->getFunction("imp_user_noinline_direct.noalloc_direct");
  ASSERT_NE(nullptr, imp_und_direct);
  EXPECT_TRUE(imp_und_direct->hasInternalLinkage());

  auto* imp_und_copy =
    module->getFunction("imp_user_noinline_direct.noalloc_checked_copy");
  ASSERT_NE(nullptr, imp_und_copy);
  llvm::MDNode* und_md =
    imp_und_copy->getMetadata(PONY_MD_NOALLOC_CHECKED_COPY);
  ASSERT_NE(nullptr, und_md);
  auto* und_target =
    llvm::dyn_cast<llvm::ValueAsMetadata>(und_md->getOperand(0));
  ASSERT_NE(nullptr, und_target);
  EXPECT_EQ(imp_und_decl, und_target->getValue());

  bool unchecked_calls_und_direct = false;
  for(auto& inst : llvm::instructions(
    *module->getFunction("unchecked_noinline_caller")))
    if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
      if(call->getCalledFunction() == imp_und_direct)
        unchecked_calls_und_direct = true;
  EXPECT_TRUE(unchecked_calls_und_direct);

  bool method_calls_und_copy = false;
  for(auto& inst : llvm::instructions(*module->getFunction("method")))
    if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
      if(call->getCalledFunction() == imp_und_copy)
        method_calls_und_copy = true;
  EXPECT_TRUE(method_calls_und_copy);
  EXPECT_EQ(nullptr,
    module->getFunction("imp_user_noinline_direct.noalloc_copy"));

  // Clean imported targets on the way are also held so 2-hop specialization
  // through them stays inlineable in checked code.
  auto* imp_clean = module->getFunction("imp_clean_on_the_way");
  ASSERT_NE(nullptr, imp_clean);
  EXPECT_TRUE(imp_clean->hasAvailableExternallyLinkage());
  EXPECT_EQ(nullptr, imp_clean->getComdat());
  EXPECT_TRUE(imp_clean->hasFnAttribute(PONY_ATTR_HELD_CHECKED));
  EXPECT_FALSE(kept("imp_clean_on_the_way", "imp_noalloc"));
  EXPECT_NE(nullptr,
    module->getFunction("imp_clean_on_the_way.noalloc_checked_copy"));

  auto* imp_rec = module->getFunction("imp_rec_on_the_way");
  ASSERT_NE(nullptr, imp_rec);
  EXPECT_TRUE(imp_rec->hasAvailableExternallyLinkage());
  EXPECT_TRUE(imp_rec->hasFnAttribute(PONY_ATTR_HELD_CHECKED));

  auto* imp_helper = module->getFunction("imp_helper");
  ASSERT_NE(nullptr, imp_helper);
  EXPECT_FALSE(imp_helper->isDeclaration());
  EXPECT_TRUE(imp_helper->hasInternalLinkage());

  auto* imp_vt_decl = module->getFunction("imp_vt_direct");
  ASSERT_NE(nullptr, imp_vt_decl);
  EXPECT_TRUE(imp_vt_decl->hasAvailableExternallyLinkage());
  EXPECT_TRUE(imp_vt_decl->hasHiddenVisibility());
  EXPECT_TRUE(imp_vt_decl->isDSOLocal());
  EXPECT_TRUE(imp_vt_decl->hasFnAttribute("pony.virtual_target"));
  EXPECT_TRUE(imp_vt_decl->hasFnAttribute(PONY_ATTR_HELD_CHECKED));
  EXPECT_EQ(imp_vt_decl,
    module->getNamedGlobal("vtable")->getInitializer()->getOperand(3));

  auto* imp_vt_direct = module->getFunction("imp_vt_direct.noalloc_direct");
  ASSERT_NE(nullptr, imp_vt_direct);
  EXPECT_FALSE(imp_vt_direct->isDeclaration());
  EXPECT_TRUE(imp_vt_direct->hasInternalLinkage());
  EXPECT_FALSE(imp_vt_direct->hasFnAttribute("pony.virtual_target"));

  bool vt_direct_keeps_noalloc = false;
  for(auto& block : *imp_vt_direct)
    for(auto& inst : block)
      if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
        if(auto* callee = call->getCalledFunction())
          if(callee->getName() == "imp_noalloc")
            vt_direct_keeps_noalloc = call->isNoInline();
  EXPECT_TRUE(vt_direct_keeps_noalloc);

  bool local_unchecked_calls_direct = false;
  for(auto& block : *module->getFunction("local_target.noalloc_unchecked"))
    for(auto& inst : block)
      if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
        if(call->getCalledFunction() == imp_vt_direct)
          local_unchecked_calls_direct = true;
  EXPECT_TRUE(local_unchecked_calls_direct);

  auto* imp_self_rec = module->getFunction("imp_self_rec");
  ASSERT_NE(nullptr, imp_self_rec);
  EXPECT_TRUE(imp_self_rec->hasAvailableExternallyLinkage());
  EXPECT_TRUE(imp_self_rec->hasFnAttribute(PONY_ATTR_HELD_CHECKED));
  EXPECT_EQ(nullptr, module->getFunction("imp_self_rec.noalloc_direct"));

  auto* imp_noalloc = module->getFunction("imp_noalloc");
  ASSERT_NE(nullptr, imp_noalloc);
  EXPECT_TRUE(imp_noalloc->hasAvailableExternallyLinkage());
  auto* imp_noalloc_copy =
    module->getFunction("imp_noalloc.noalloc_checked_copy");
  ASSERT_NE(nullptr, imp_noalloc_copy);
  EXPECT_TRUE(imp_noalloc_copy->hasFnAttribute(PONY_ATTR_CHECKED_ONLY));

  auto* imp_ffi = module->getFunction("imp_ffi");
  ASSERT_NE(nullptr, imp_ffi);
  EXPECT_TRUE(imp_ffi->hasAvailableExternallyLinkage());

  // Imported virtual targets are also localized when no calls need to be kept
  // noinline.
  parse(
    "@vtable = private constant [1 x ptr] [ptr @imp_target]\n"
    "define available_externally void @imp_target() unnamed_addr #2 {\n"
    "  ret void\n"
    "}\n"
    "define void @method(ptr %f) #0 {\n"
    "  call void %f() \"pony.noalloc\"\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #2 = { \"pony.virtual_target\"=\"imp_target\" "
      "\"pony.generated\" }\n");
  run<pony::KeepNoAllocCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  auto* imp_target = module->getFunction("imp_target");
  ASSERT_NE(nullptr, imp_target);
  EXPECT_TRUE(imp_target->hasInternalLinkage());
  EXPECT_FALSE(imp_target->hasFnAttribute("pony.virtual_target"));
}

TEST_F(NoAllocIRTest, KeepNoAllocCallsStructuralUnboxWrapper)
{
  parse(
    "@vtable = private constant [3 x ptr] "
      "[ptr @merged_unbox, ptr @non_wrapper, ptr @mixed_wrapper]\n"
    "define void @caller(ptr %fn) #0 {\n"
    "  call void %fn(ptr null) \"pony.noalloc\"\n"
    "  ret void\n"
    "}\n"
    "define void @merged_unbox(ptr %x) #1 {\n"
    "  call void @imp_noalloc_target(ptr %x) #0\n"
    "  ret void\n"
    "}\n"
    "define void @non_wrapper(ptr %x) #1 {\n"
    "  call void @imp_unrelated(ptr %x)\n"
    "  ret void\n"
    "}\n"
    "define void @mixed_wrapper(ptr %x) #1 {\n"
    "  call void @imp_noalloc_target(ptr %x) #0\n"
    "  call void @imp_from_mixed(ptr %x)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_noalloc_target(ptr %x) "
      "unnamed_addr #0 {\n"
    "  call void @imp_helper_from_unbox()\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_helper_from_unbox() "
      "unnamed_addr #1 { ret void }\n"
    "define available_externally void @imp_unrelated(ptr %x) "
      "unnamed_addr #1 { ret void }\n"
    "define available_externally void @imp_from_mixed(ptr %x) "
      "unnamed_addr #1 { ret void }\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n");
  run<pony::KeepNoAllocCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  EXPECT_TRUE(
    module->getFunction("imp_helper_from_unbox")->hasInternalLinkage());
  EXPECT_TRUE(
    module->getFunction("imp_unrelated")->hasAvailableExternallyLinkage());
  EXPECT_TRUE(
    module->getFunction("imp_from_mixed")->hasAvailableExternallyLinkage());
}

TEST_F(NoAllocIRTest, KeepNoAllocCallsEmptyToKeepAndSelectiveWiring)
{
  // Part 1: When no function in `seen` allocates, no checked copies are
  // created for imported \noalloc\ functions.
  parse(
    "define void @clean_caller(ptr %p) #0 {\n"
    "  call void @imp_ptr(ptr %p) \"pony.noalloc\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_ptr(ptr %p) unnamed_addr #1 {\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { noinline \"pony.noalloc\" \"pony.generated\" }\n");
  run<pony::KeepNoAllocCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_EQ(nullptr, module->getFunction("imp_ptr.noalloc_checked_copy"));

  // Part 2: With an allocating caller and empty to_keep, pointer/tuple
  // imported \noalloc\ functions get checked copies (with self-calls remapped)
  // while scalar-only ones do not; only allocating callers and checked copies
  // pre-wire noinline calls.
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "define i64 @alloc_caller(ptr %ctx) #0 {\n"
    "  %b = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  %t0 = insertvalue {ptr, i64} poison, ptr %b, 0\n"
    "  %t1 = insertvalue {ptr, i64} %t0, i64 1, 1\n"
    "  %a = call i64 @imp_tup({ptr, i64} %t1) \"pony.noalloc\"\n"
    "  %c = call i64 @imp_inline_ptr(ptr %b) \"pony.noalloc\"\n"
    "  %d = call i64 @imp_scalar(i64 5) \"pony.noalloc\"\n"
    "  %e = call i64 @imp_noipa(ptr %b) \"pony.noalloc\"\n"
    "  %s = add i64 %a, %c\n"
    "  %t = add i64 %s, %d\n"
    "  %r = add i64 %t, %e\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @non_alloc_caller({ptr, i64} %t) #0 {\n"
    "  %a = call i64 @imp_tup({ptr, i64} %t) \"pony.noalloc\"\n"
    "  ret i64 %a\n"
    "}\n"
    "define available_externally i64 @imp_tup({ptr, i64} %t) "
      "unnamed_addr #1 {\n"
    "  %p = extractvalue {ptr, i64} %t, 0\n"
    "  %r = call i64 @imp_rec(ptr %p, i64 1) \"pony.noalloc\"\n"
    "  ret i64 %r\n"
    "}\n"
    "define available_externally i64 @imp_rec(ptr %p, i64 %n) "
      "unnamed_addr #1 {\n"
    "  %c = icmp eq i64 %n, 0\n"
    "  br i1 %c, label %done, label %rec\n"
    "rec:\n"
    "  %m = sub i64 %n, 1\n"
    "  %r = call i64 @imp_rec(ptr %p, i64 %m) \"pony.noalloc\"\n"
    "  ret i64 %r\n"
    "done:\n"
    "  ret i64 0\n"
    "}\n"
    "define available_externally i64 @imp_inline_ptr(ptr %p) "
      "unnamed_addr #0 {\n"
    "  ret i64 1\n"
    "}\n"
    "define available_externally i64 @imp_scalar(i64 %n) unnamed_addr #1 {\n"
    "  ret i64 %n\n"
    "}\n"
    "define available_externally i64 @imp_noipa(ptr %p) unnamed_addr #2 {\n"
    "  ret i64 2\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { noinline \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #2 = { noinline noipa \"pony.noalloc\" \"pony.generated\" }\n");
  run<pony::KeepNoAllocCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  EXPECT_NE(nullptr, module->getFunction("imp_tup.noalloc_checked_copy"));
  EXPECT_NE(nullptr, module->getFunction("imp_rec.noalloc_checked_copy"));
  EXPECT_NE(nullptr,
    module->getFunction("imp_inline_ptr.noalloc_checked_copy"));
  EXPECT_EQ(nullptr, module->getFunction("imp_scalar.noalloc_checked_copy"));
  EXPECT_EQ(nullptr, module->getFunction("imp_noipa.noalloc_checked_copy"));

  // Allocating caller and 2-hop checked copy wire noinline calls; non-noinline
  // callee, noipa callee, and non-allocating caller stay on original symbols.
  EXPECT_TRUE(has_call("alloc_caller", "imp_tup.noalloc_checked_copy"));
  EXPECT_TRUE(has_call("alloc_caller", "imp_inline_ptr"));
  EXPECT_TRUE(has_call("alloc_caller", "imp_noipa"));
  EXPECT_TRUE(has_call("non_alloc_caller", "imp_tup"));
  EXPECT_TRUE(has_call("imp_tup.noalloc_checked_copy",
    "imp_rec.noalloc_checked_copy"));
  EXPECT_TRUE(has_call("imp_rec.noalloc_checked_copy",
    "imp_rec.noalloc_checked_copy"));
}

TEST_F(NoAllocIRTest, KeepNoAllocCallsCloneBeforeRedirectAndLocalAllocFlow)
{
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "@vtable = private constant [4 x ptr] "
      "[ptr @vt_local, ptr @vt_noinline, ptr @vt_imp, ptr @vt_imp2]\n"
    "define void @start(ptr %fn, ptr %p) #0 {\n"
    "  call void %fn(ptr %p) \"pony.recorded_call\"=\"m_vt\"\n"
    "  ret void\n"
    "}\n"
    "define void @shared(ptr %fn, ptr %p) #1 {\n"
    "  call void @start(ptr %fn, ptr %p) #5\n"
    "  ret void\n"
    "}\n"
    "define void @mid_helper(ptr %fn, ptr %p) #1 {\n"
    "  call void @vt_local(ptr %fn, ptr %p)\n"
    "  ret void\n"
    "}\n"
    "define void @vt_local(ptr %fn, ptr %p) #2 {\n"
    "  %tmp = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  call void @shared(ptr %fn, ptr %p)\n"
    "  ret void\n"
    "}\n"
    "define void @vt_noinline(ptr %fn, ptr %p) #3 {\n"
    "  call void @vt_local(ptr %fn, ptr %p)\n"
    "  call void @vt_noinline(ptr %fn, ptr %p)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @vt_imp2(ptr %fn, ptr %p, ptr %ctx) "
      "unnamed_addr #6 {\n"
    "  %y = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @vt_local(ptr %fn, ptr %p)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @vt_imp(ptr %fn, ptr %p, ptr %ctx) "
      "unnamed_addr #4 {\n"
    "  %x = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @vt_imp2(ptr %fn, ptr %p, ptr %ctx)\n"
    "  ret void\n"
    "}\n"
    "define void @checked_caller(ptr %fn, ptr %ctx) #0 {\n"
    "  %b = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @vt_local(ptr %fn, ptr %b)\n"
    "  call void @vt_noinline(ptr %fn, ptr %b)\n"
    "  call void @mid_helper(ptr %fn, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @clean_checked_caller(ptr %fn, ptr %p) #0 {\n"
    "  call void @vt_noinline(ptr %fn, ptr %p)\n"
    "  ret void\n"
    "}\n"
    "define void @unchecked_caller(ptr %fn, ptr %p, ptr %ctx) #1 {\n"
    "  call void @vt_imp(ptr %fn, ptr %p, ptr %ctx)\n"
    "  call void @mid_helper(ptr %fn, ptr %p)\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { \"pony.virtual_target\"=\"vt_local\" "
      "\"pony.generated\" }\n"
    "attributes #3 = { noinline \"pony.virtual_target\"=\"vt_noinline\" "
      "\"pony.generated\" }\n"
    "attributes #4 = { \"pony.virtual_target\"=\"vt_imp\" "
      "\"pony.generated\" }\n"
    "attributes #5 = { \"pony.noalloc\" }\n"
    "attributes #6 = { \"pony.virtual_target\"=\"vt_imp2\" "
      "\"pony.generated\" }\n"
    "!pony.call.targets = !{!0}\n"
    "!0 = !{!\"m_vt\", !\"vt_local\", !\"VTLocal\"}\n");
  run<pony::KeepNoAllocCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  EXPECT_TRUE(
    has_call("vt_noinline.noalloc_version", "vt_local.noalloc_copy"));
  EXPECT_TRUE(has_call("vt_noinline.noalloc_version",
    "vt_noinline.noalloc_version"));
  EXPECT_TRUE(has_call("vt_noinline", "vt_local.noalloc_unchecked"));
  EXPECT_TRUE(
    has_call("clean_checked_caller", "vt_noinline.noalloc_version"));
  EXPECT_EQ(nullptr, module->getFunction("vt_noinline.noalloc_copy"));
  EXPECT_TRUE(
    has_call("checked_caller", "vt_noinline.noalloc_alloc_copy"));

  // Helper cloned for checked_caller before redirecting unchecked callers.
  EXPECT_TRUE(has_call("mid_helper.noalloc_alloc_copy",
    "vt_local.noalloc_alloc_copy"));
  EXPECT_TRUE(has_call("mid_helper", "vt_local.noalloc_unchecked"));

  // 2-hop imported->imported->local unchecked direct call chain.
  EXPECT_TRUE(has_call("unchecked_caller", "vt_imp.noalloc_direct"));
  EXPECT_TRUE(has_call("vt_imp.noalloc_direct", "vt_imp2.noalloc_direct"));
  EXPECT_TRUE(
    has_call("vt_imp2.noalloc_direct", "vt_local.noalloc_unchecked"));

  // @vt_local takes an opaque %p parameter, so LocalAllocFlow must keep it on
  // the clean @shared.noalloc_copy rather than tainting it via @checked_caller.
  EXPECT_TRUE(has_call("vt_local", "shared.noalloc_copy"));
  EXPECT_FALSE(has_call("vt_local", "shared.noalloc_alloc_copy"));

  // KeepNoAllocCalls must not mark an indirect call whose signature matches
  // only a function-level noinline \noalloc\ function, while still marking an
  // indirect call matching an inlineable target-reaching \noalloc\ function.
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "@vtable = private constant [3 x ptr] "
      "[ptr @ni_start, ptr @inline_start, ptr @vt_alloc]\n"
    "define available_externally void @kept_imp_na(ptr %ctx) #0 {\n"
    "  %tmp = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define void @vt_alloc(ptr %ctx) #2 {\n"
    "  %tmp = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @kept_imp_na(ptr %ctx)\n"
    "  ret void\n"
    "}\n"
    "define void @ni_start(ptr %fn, ptr %p) #3 {\n"
    "  call void %fn(ptr %p) \"pony.recorded_call\"=\"m_vt\"\n"
    "  ret void\n"
    "}\n"
    "define void @inline_start(ptr %fn, ptr %p, i64 %tag) #0 {\n"
    "  call void %fn(ptr %p) \"pony.recorded_call\"=\"m_vt\"\n"
    "  ret void\n"
    "}\n"
    "define void @checked_ind(ptr %cb_ni, ptr %cb_inl, ptr %fn, ptr %p) #0 {\n"
    "  call void %cb_ni(ptr %fn, ptr %p) #4\n"
    "  call void %cb_inl(ptr %fn, ptr %p, i64 1) #4\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #2 = { \"pony.virtual_target\"=\"vt_alloc\" "
      "\"pony.generated\" }\n"
    "attributes #3 = { noinline \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #4 = { \"pony.noalloc\" \"pony.can_run_noalloc\" }\n"
    "!pony.call.targets = !{!0}\n"
    "!0 = !{!\"m_vt\", !\"vt_alloc\", !\"VTAlloc\"}\n");
  run<pony::KeepNoAllocCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  unsigned ind_seen = 0;
  for(auto& inst : llvm::instructions(*module->getFunction("checked_ind")))
  {
    if(auto* cb = llvm::dyn_cast<llvm::CallBase>(&inst))
    {
      if(cb->arg_size() == 2)
      {
        EXPECT_FALSE(
          cb->getAttributes().hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE));
        EXPECT_FALSE(cb->getAttributes().hasFnAttr(llvm::Attribute::NoInline));
      }
      else
      {
        EXPECT_TRUE(
          cb->getAttributes().hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE));
        EXPECT_TRUE(cb->getAttributes().hasFnAttr(llvm::Attribute::NoInline));
      }
      ind_seen++;
    }
  }
  EXPECT_EQ(2u, ind_seen);

  // KeepNoAllocCalls must not pre-wire imported \noalloc, noinline\ copies
  // that can reach a call NoAllocCheck records or rejects (including via
  // inlineable \noalloc\ callees or indirect can_run_noalloc calls). Without
  // inlining between passes, ResolveCheckedCalls prunes only copies still
  // exposing such calls along non-\noalloc\ paths.
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "declare void @unknown_c_fn()\n"
    "declare i64 @strlen(ptr)\n"
    "define available_externally void @imp_alloc_na() #3 {\n"
    "  %p = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @mid_na_rec(ptr %fn, ptr %b) #0 {\n"
    "  call void %fn(ptr %b) \"pony.recorded_call\"=\"m_dyn\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @mid_ni_na_rec(ptr %fn, ptr %b) #3 {\n"
    "  call void %fn(ptr %b) \"pony.recorded_call\"=\"m_dyn\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_vt_clean(ptr %b) #5 {\n"
    "  call void @imp_alloc_na() \"pony.noalloc\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_vt_dirty(ptr %fn, ptr %b) #5 {\n"
    "  call void @imp_alloc_na() \"pony.noalloc\"\n"
    "  call void %fn(ptr %b) \"pony.recorded_call\"=\"m_dyn\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_dyn_ni(ptr %fn, ptr %b) #3 {\n"
    "  call void %fn(ptr %b) \"pony.recorded_call\"=\"m_dyn\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_via_na_ni(ptr %fn, ptr %b) #3 {\n"
    "  call void @mid_na_rec(ptr %fn, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_via_ni_na_ni(ptr %fn, ptr %b) #3 {\n"
    "  call void @mid_ni_na_rec(ptr %fn, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_via_cs_ni_na_ni("
      "ptr %fn, ptr %b) #3 {\n"
    "  call void @mid_na_rec(ptr %fn, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_via_tr_na_ni("
      "ptr %fn, ptr %b) #3 {\n"
    "  call void @mid_na_rec(ptr %fn, ptr %b) #7\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_ind_tr_na_ni("
      "ptr %fn, ptr %b) #3 {\n"
    "  call void %fn(ptr %b) #8\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_devirt_rec_na_ni("
      "ptr %fn, ptr %b) #3 {\n"
    "  call void @mid_na_rec(ptr %fn, ptr %b) "
      "\"pony.recorded_call\"=\"m_mix\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_devirt_vt_clean(ptr %b) #3 {\n"
    "  call void @imp_vt_clean(ptr %b) \"pony.recorded_call\"=\"m_vt\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_devirt_vt_dirty("
      "ptr %fn, ptr %b) #3 {\n"
    "  call void @imp_vt_dirty(ptr %fn, ptr %b) "
      "\"pony.recorded_call\"=\"m_vt\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_ind_na_ni(ptr %fn, ptr %b) #3 {\n"
    "  call void %fn(ptr %b) #4\n"
    "  ret void\n"
    "}\n"
    "@kept = global ptr null\n"
    "define available_externally void @imp_alloc_copy(ptr %ctx, ptr %b) #3 {\n"
    "  %q = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store ptr %q, ptr @kept\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_c_ffi_copy(ptr %b) #3 {\n"
    "  call void @unknown_c_fn()\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_bare_ind_copy("
      "ptr %fn, ptr %b) #3 {\n"
    "  call void %fn(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally i64 @imp_strlen_copy(ptr %b) #3 {\n"
    "  %n = call i64 @strlen(ptr %b)\n"
    "  ret i64 %n\n"
    "}\n"
    "define void @alloc_caller(ptr %ctx, ptr %fn) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @imp_dyn_ni(ptr %fn, ptr %p)\n"
    "  call void @imp_via_na_ni(ptr %fn, ptr %p)\n"
    "  call void @imp_via_ni_na_ni(ptr %fn, ptr %p)\n"
    "  call void @imp_via_cs_ni_na_ni(ptr %fn, ptr %p)\n"
    "  call void @imp_via_tr_na_ni(ptr %fn, ptr %p)\n"
    "  call void @imp_ind_tr_na_ni(ptr %fn, ptr %p)\n"
    "  call void @imp_devirt_rec_na_ni(ptr %fn, ptr %p)\n"
    "  call void @imp_devirt_vt_clean(ptr %p)\n"
    "  call void @imp_devirt_vt_dirty(ptr %fn, ptr %p)\n"
    "  call void @imp_ind_na_ni(ptr %fn, ptr %p)\n"
    "  call void @imp_alloc_copy(ptr %ctx, ptr %p)\n"
    "  call void @imp_c_ffi_copy(ptr %p)\n"
    "  call void @imp_bare_ind_copy(ptr %fn, ptr %p)\n"
    "  %n = call i64 @imp_strlen_copy(ptr %p)\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #3 = { noinline \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #4 = { \"pony.noalloc\" \"pony.can_run_noalloc\" }\n"
    "attributes #5 = { noinline \"pony.virtual_target\"=\"vt\" "
      "\"pony.generated\" }\n"
    "attributes #6 = { noinline }\n"
    "attributes #7 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n"
    "attributes #8 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" \"pony.can_run_noalloc\" }\n");
  run<pony::KeepNoAllocCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_NE(nullptr, module->getFunction("imp_vt_clean.noalloc_checked_copy"));
  EXPECT_NE(nullptr, module->getFunction("imp_vt_dirty.noalloc_checked_copy"));
  EXPECT_TRUE(has_call("alloc_caller", "imp_dyn_ni"));
  EXPECT_TRUE(has_call("alloc_caller", "imp_via_na_ni"));
  EXPECT_TRUE(has_call("alloc_caller", "imp_via_tr_na_ni"));
  EXPECT_TRUE(has_call("alloc_caller", "imp_ind_tr_na_ni"));
  EXPECT_TRUE(has_call("alloc_caller", "imp_devirt_rec_na_ni"));
  EXPECT_TRUE(has_call("alloc_caller", "imp_devirt_vt_dirty"));
  EXPECT_TRUE(has_call("alloc_caller", "imp_ind_na_ni"));
  EXPECT_TRUE(has_call("alloc_caller", "imp_alloc_copy"));
  EXPECT_TRUE(has_call("alloc_caller", "imp_c_ffi_copy"));
  EXPECT_TRUE(has_call("alloc_caller", "imp_bare_ind_copy"));
  EXPECT_FALSE(has_call("alloc_caller", "imp_dyn_ni.noalloc_checked_copy"));
  EXPECT_FALSE(
    has_call("alloc_caller", "imp_via_na_ni.noalloc_checked_copy"));
  EXPECT_FALSE(
    has_call("alloc_caller", "imp_via_tr_na_ni.noalloc_checked_copy"));
  EXPECT_FALSE(
    has_call("alloc_caller", "imp_ind_tr_na_ni.noalloc_checked_copy"));
  EXPECT_FALSE(
    has_call("alloc_caller", "imp_devirt_rec_na_ni.noalloc_checked_copy"));
  EXPECT_FALSE(
    has_call("alloc_caller", "imp_devirt_vt_dirty.noalloc_checked_copy"));
  EXPECT_FALSE(
    has_call("alloc_caller", "imp_ind_na_ni.noalloc_checked_copy"));
  EXPECT_FALSE(
    has_call("alloc_caller", "imp_alloc_copy.noalloc_checked_copy"));
  EXPECT_FALSE(
    has_call("alloc_caller", "imp_c_ffi_copy.noalloc_checked_copy"));
  EXPECT_FALSE(
    has_call("alloc_caller", "imp_bare_ind_copy.noalloc_checked_copy"));
  EXPECT_TRUE(
    has_call("alloc_caller", "imp_via_ni_na_ni.noalloc_checked_copy"));
  EXPECT_TRUE(
    has_call("alloc_caller", "imp_via_cs_ni_na_ni.noalloc_checked_copy"));
  EXPECT_TRUE(
    has_call("alloc_caller", "imp_devirt_vt_clean.noalloc_checked_copy"));
  EXPECT_TRUE(
    has_call("alloc_caller", "imp_strlen_copy.noalloc_checked_copy"));
  run<pony::ResolveCheckedCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(has_call("alloc_caller", "imp_dyn_ni"));
  EXPECT_TRUE(has_call("alloc_caller", "imp_devirt_vt_dirty"));
  EXPECT_TRUE(has_call("alloc_caller", "imp_alloc_copy"));
  EXPECT_TRUE(has_call("alloc_caller", "imp_c_ffi_copy"));
  EXPECT_TRUE(has_call("alloc_caller", "imp_bare_ind_copy"));
  EXPECT_EQ(nullptr, module->getFunction("imp_dyn_ni.noalloc_checked_copy"));
  EXPECT_EQ(nullptr,
    module->getFunction("imp_devirt_vt_dirty.noalloc_checked_copy"));
  EXPECT_EQ(nullptr,
    module->getFunction("imp_alloc_copy.noalloc_checked_copy"));
  EXPECT_EQ(nullptr,
    module->getFunction("imp_c_ffi_copy.noalloc_checked_copy"));
  EXPECT_EQ(nullptr,
    module->getFunction("imp_bare_ind_copy.noalloc_checked_copy"));
  EXPECT_TRUE(
    has_call("alloc_caller", "imp_via_na_ni.noalloc_checked_copy"));
  EXPECT_TRUE(
    has_call("alloc_caller", "imp_via_tr_na_ni.noalloc_checked_copy"));
  EXPECT_TRUE(
    has_call("alloc_caller", "imp_ind_tr_na_ni.noalloc_checked_copy"));
  EXPECT_TRUE(
    has_call("alloc_caller", "imp_devirt_rec_na_ni.noalloc_checked_copy"));
  EXPECT_TRUE(
    has_call("alloc_caller", "imp_ind_na_ni.noalloc_checked_copy"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsInlinesAndReleasesTargetReach)
{
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "declare void @llvm.memcpy.p0.p0.i64(ptr, ptr, i64, i1)\n"
    "@keep_checked_only = constant [1 x ptr] [ptr @checked_only_caller]\n"
    "define ptr @id_ret(ptr returned %p) #1 { ret ptr %p }\n"
    "define {ptr, i1} @new_ctor(ptr %p) #1 {\n"
    "  %r0 = insertvalue {ptr, i1} poison, ptr %p, 0\n"
    "  %r1 = insertvalue {ptr, i1} %r0, i1 true, 1\n"
    "  ret {ptr, i1} %r1\n"
    "}\n"
    "define i64 @held_local(ptr %p) #2 { ret i64 11 }\n"
    "define available_externally i64 @held_imp(ptr %p) unnamed_addr #3 {\n"
    "  ret i64 22\n"
    "}\n"
    "define void @tr_callee(ptr %p) #0 {\n"
    "  call void %p() \"pony.recorded_call\"=\"m_dyn\"\n"
    "  ret void\n"
    "}\n"
    "define void @tr_tup({ptr, i64} %t) #0 {\n"
    "  %p = extractvalue {ptr, i64} %t, 0\n"
    "  call void %p() \"pony.recorded_call\"=\"m_dyn\"\n"
    "  ret void\n"
    "}\n"
    "define void @tr_held_inline(ptr %p) #7 { ret void }\n"
    "define void @tr_user_noinline(ptr %p) #8 { ret void }\n"
    "define void @held_two_hop(ptr %p) #2 {\n"
    "  call void @tr_callee(ptr %p) #6\n"
    "  ret void\n"
    "}\n"
    "define i64 @mut_a(i64 %n) #2 {\n"
    "  %c = icmp eq i64 %n, 0\n"
    "  br i1 %c, label %done, label %rec\n"
    "rec:\n"
    "  %m = sub i64 %n, 1\n"
    "  %r = call i64 @mut_b(i64 %m)\n"
    "  ret i64 %r\n"
    "done:\n"
    "  ret i64 1\n"
    "}\n"
    "define i64 @mut_b(i64 %n) #2 {\n"
    "  %r = call i64 @mut_c(i64 %n)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @mut_c(i64 %n) #2 {\n"
    "  %r = call i64 @mut_a(i64 %n)\n"
    "  ret i64 %r\n"
    "}\n"
    "define void @non_viable(ptr %addr) #2 {\n"
    "  indirectbr ptr %addr, [label %a, label %b]\n"
    "a:\n"
    "  ret void\n"
    "b:\n"
    "  ret void\n"
    "}\n"
    "define i64 @checked_fn(ptr %ctx, ptr %addr) #0 {\n"
    "  call void @non_viable(ptr %addr)\n"
    "  %b = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  %slot = alloca ptr\n"
    "  store ptr %b, ptr %slot\n"
    "  %dst = alloca ptr\n"
    "  call void @llvm.memcpy.p0.p0.i64(ptr %dst, ptr %slot, i64 8, i1 false)\n"
    "  %copied = load ptr, ptr %dst\n"
    "  %loaded = load ptr, ptr %slot\n"
    "  %ret = call ptr @id_ret(ptr %loaded)\n"
    "  %ctor = call {ptr, i1} @new_ctor(ptr %b) \"pony.newcall\"\n"
    "  %cptr = extractvalue {ptr, i1} %ctor, 0\n"
    "  %t0 = insertvalue {ptr, i64} poison, ptr %cptr, 0\n"
    "  %t1 = insertvalue {ptr, i64} %t0, i64 3, 1\n"
    "  call void @tr_callee(ptr %copied) #6\n"
    "  call void @tr_callee(ptr %ret) #6\n"
    "  call void @tr_tup({ptr, i64} %t1) #6\n"
    "  call void @tr_held_inline(ptr %b) #6\n"
    "  call void @tr_user_noinline(ptr %b) #6\n"
    "  call void @held_two_hop(ptr %b)\n"
    "  %x = call i64 @held_local(ptr %b)\n"
    "  %y = call i64 @held_imp(ptr %b)\n"
    "  %s = add i64 %x, %y\n"
    "  ret i64 %s\n"
    "}\n"
    "define internal i64 @checked_only_caller(ptr %p) #5 {\n"
    "  %x = call i64 @held_local(ptr %p)\n"
    "  ret i64 %x\n"
    "}\n"
    "define i64 @standalone_version(ptr %arg) #1 !pony.noalloc.version !0 {\n"
    "  call void @held_two_hop(ptr %arg)\n"
    "  %x = call i64 @held_local(ptr %arg)\n"
    "  ret i64 %x\n"
    "}\n"
    "define i64 @unchecked_fn(ptr %p) #1 {\n"
    "  %x = call i64 @held_local(ptr %p)\n"
    "  ret i64 %x\n"
    "}\n"
    "define i64 @unversioned_vt(ptr %p) #4 {\n"
    "  %x = call i64 @held_local(ptr %p)\n"
    "  ret i64 %x\n"
    "}\n"
    "define available_externally i64 @imp_noalloc_caller(ptr %p) #0 {\n"
    "  %x = call i64 @held_local(ptr %p)\n"
    "  ret i64 %x\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { noinline noduplicate noipa \"pony.held_checked\"=\"\" "
      "\"pony.virtual_target\"=\"held_local\" \"pony.generated\" }\n"
    "attributes #3 = { noinline noduplicate noipa \"pony.held_checked\"=\"\" "
      "\"pony.virtual_target\"=\"held_imp\" \"pony.generated\" }\n"
    "attributes #4 = { \"pony.virtual_target\"=\"unversioned_vt\" "
      "\"pony.generated\" }\n"
    "attributes #5 = { \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #6 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n"
    "attributes #7 = { noinline \"pony.held_inline\"=\"\" "
      "\"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #8 = { noinline \"pony.noalloc\" \"pony.generated\" }\n"
    "!0 = !{ptr @unversioned_vt}\n");
  run_inline_held();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  EXPECT_TRUE(has_call("checked_fn", "non_viable"));
  EXPECT_FALSE(has_call("checked_fn", "held_local"));
  EXPECT_FALSE(has_call("checked_fn", "held_imp"));
  EXPECT_FALSE(has_call("checked_fn", "held_two_hop"));
  EXPECT_FALSE(has_call("checked_fn", "tr_callee"));
  EXPECT_FALSE(has_call("checked_fn", "tr_tup"));
  EXPECT_FALSE(has_call("checked_fn", "tr_held_inline"));
  EXPECT_TRUE(has_call("checked_fn", "tr_user_noinline"));
  EXPECT_FALSE(kept("checked_fn", "tr_user_noinline"));
  EXPECT_FALSE(has_tr_attr("checked_fn", "tr_user_noinline"));
  EXPECT_TRUE(module->getFunction("tr_user_noinline")->hasFnAttribute(
    llvm::Attribute::NoInline));
  auto* checked_fn = module->getFunction("checked_fn");
  EXPECT_FALSE(checked_fn->hasFnAttribute(llvm::Attribute::NoInline));
  EXPECT_FALSE(checked_fn->hasFnAttribute(llvm::Attribute::NoDuplicate));
  EXPECT_FALSE(checked_fn->hasFnAttribute(llvm::Attribute::NoIPA));

  EXPECT_FALSE(has_call("checked_only_caller", "held_local"));
  EXPECT_FALSE(has_call("standalone_version", "held_local"));
  EXPECT_FALSE(has_call("standalone_version", "held_two_hop"));
  EXPECT_TRUE(has_call("standalone_version", "tr_callee"));
  EXPECT_TRUE(kept("standalone_version", "tr_callee"));

  EXPECT_TRUE(has_call("unchecked_fn", "held_local"));
  EXPECT_TRUE(has_call("unversioned_vt", "held_local"));
  EXPECT_TRUE(has_call("imp_noalloc_caller", "held_local"));

  // 3-node mutual recursion inlines once and stops on UR.InlinedInternalEdges.
  EXPECT_FALSE(has_call("mut_a", "mut_b"));
  EXPECT_TRUE(has_call("mut_a", "mut_a") || has_call("mut_a", "mut_c"));
}

// The parameter is whether the second stage of the pass runs too. It must keep
// the releases of the first stage, and it can add more. HeapToStack doesn't run
// between them, because it would remove the allocations in the callees.
class HeldCheckedTargetsCallerTest : public NoAllocIRTest,
  public testing::WithParamInterface<bool>
{
protected:
  void run_stages()
  {
    using Pass = pony::InlineHeldCheckedTargets;
    llvm::CGSCCPassManager passes;
    passes.addPass(Pass(Pass::Stage::First));

    if(GetParam())
      passes.addPass(Pass(Pass::Stage::Second));

    run_cgscc(std::move(passes));
  }
};

INSTANTIATE_TEST_SUITE_P(NoAllocIRTest, HeldCheckedTargetsCallerTest,
  testing::Bool(), [](const testing::TestParamInfo<bool>& info) {
    return info.param ? "BothStages" : "FirstStage";
  });

TEST_P(HeldCheckedTargetsCallerTest, ReleasesCleanParamForwarding)
{
  parse(
    "%Desc = type { ptr, ptr }\n"
    "%Obj = type { ptr }\n"
    "@llvm.compiler.used = appending global [7 x ptr] "
      "[ptr @detached_clean.copy, ptr @detached_bad.copy, "
      " ptr @live_held.fallback, ptr @cyc_vt.noalloc_version, "
      " ptr @noinline_vt.noalloc_version, ptr @noinline_imp.copy, "
      " ptr @recheck_vt.noalloc_version], "
      "section \"llvm.metadata\"\n"
    "@clean_desc = available_externally constant %Desc "
      "{ ptr null, ptr @clean_target }\n"
    "@clean_inst = available_externally constant %Obj { ptr @clean_desc }\n"
    "@detached_clean_desc = available_externally constant %Desc "
      "{ ptr null, ptr @detached_clean }\n"
    "@detached_clean_inst = available_externally constant %Obj "
      "{ ptr @detached_clean_desc }\n"
    "@live_held_desc = available_externally constant %Desc "
      "{ ptr null, ptr @live_held }\n"
    "@live_held_inst = available_externally constant %Obj "
      "{ ptr @live_held_desc }\n"
    "@cyc_desc = dso_local constant %Desc { ptr null, ptr @cyc_vt }\n"
    "@cyc_inst = dso_local constant %Obj { ptr @cyc_desc }\n"
    "@recheck_desc = dso_local constant %Desc { ptr null, ptr @recheck_vt }\n"
    "@recheck_inst = dso_local constant %Obj { ptr @recheck_desc }\n"
    "@clean_cyc_desc = available_externally constant %Desc "
      "{ ptr null, ptr @clean_cyc_target }\n"
    "@clean_cyc_inst = available_externally constant %Obj "
      "{ ptr @clean_cyc_desc }\n"
    "@after_rec_desc = available_externally constant %Desc "
      "{ ptr null, ptr @after_rec_target }\n"
    "@after_rec_inst = available_externally constant %Obj "
      "{ ptr @after_rec_desc }\n"
    "@ext_inst = external constant %Obj\n"
    "@decl_only_desc = available_externally constant %Desc "
      "{ ptr null, ptr @decl_only }\n"
    "@decl_only_inst = available_externally constant %Obj "
      "{ ptr @decl_only_desc }\n"
    "@ffi_desc = available_externally constant %Desc "
      "{ ptr null, ptr @ffi_target }\n"
    "@ffi_inst = available_externally constant %Obj { ptr @ffi_desc }\n"
    "@non_gen_desc = available_externally constant %Desc "
      "{ ptr null, ptr @non_gen_target }\n"
    "@non_gen_inst = available_externally constant %Obj "
      "{ ptr @non_gen_desc }\n"
    "@dyn_body_desc = available_externally constant %Desc "
      "{ ptr null, ptr @dyn_body_target }\n"
    "@dyn_body_inst = available_externally constant %Obj "
      "{ ptr @dyn_body_desc }\n"
    "@unimp_call_desc = available_externally constant %Desc "
      "{ ptr null, ptr @calls_unimp_gen }\n"
    "@unimp_call_inst = available_externally constant %Obj "
      "{ ptr @unimp_call_desc }\n"
    "@det_bad_call_desc = available_externally constant %Desc "
      "{ ptr null, ptr @calls_detached_bad }\n"
    "@det_bad_call_inst = available_externally constant %Obj "
      "{ ptr @det_bad_call_desc }\n"
    "@keep_all = constant [15 x ptr] "
      "[ptr @noinline_vt.noalloc_version, ptr @noinline_imp.copy, "
      " ptr @noinline_helper.noalloc_copy, ptr @held_caller, "
      " ptr @local_noalloc_caller, ptr @neg_dynamic, ptr @neg_swap, "
      " ptr @neg_volatile, ptr @neg_ext_desc, ptr @neg_decl_target, "
      " ptr @neg_ffi_target, ptr @neg_non_gen, ptr @neg_dyn_body, "
      " ptr @neg_unimp_gen_call, ptr @neg_scalar_only]\n"
    "@keep_more = constant [7 x ptr] "
      "[ptr @neg_det_bad_call, ptr @strip_zero_recorded, "
      " ptr @strip_zero_rec_scalar, ptr @strip_zero_rec_held_inline, "
      " ptr @clean_cyc_caller, ptr @after_rec_caller, "
      " ptr @recheck_vt.noalloc_version]\n"
    "declare void @detached_clean(ptr, ptr) #1\n"
    "declare void @detached_bad(ptr, ptr) #1\n"
    "declare void @decl_only(ptr, ptr) #1\n"
    "declare void @unimp_gen_decl(ptr) #1\n"
    "define available_externally void @ffi_target(ptr %j, ptr %b) #7 {\n"
    "  ret void\n"
    "}\n"
    "define void @non_gen_target(ptr %j, ptr %b) { ret void }\n"
    "define available_externally void @clean_target(ptr %j, ptr %b) #1 {\n"
    "  ret void\n"
    "}\n"
    "define internal void @detached_clean.copy.spec(ptr %j, ptr %b) #4 "
      "!pony.noalloc.checked_copy !0 {\n"
    "  call void %b() \"pony.recorded_call\"=\"m_dyn\"\n"
    "  ret void\n"
    "}\n"
    "define internal void @detached_clean.copy(ptr %j, ptr %b) #4 "
      "!pony.noalloc.checked_copy !0 {\n"
    "  ret void\n"
    "}\n"
    "define internal void @detached_bad.copy(ptr %j, ptr %b) #4 "
      "!pony.noalloc.checked_copy !1 {\n"
    "  call void %b() \"pony.recorded_call\"=\"m_dyn\"\n"
    "  ret void\n"
    "}\n"
    // Fallback copy has an unresolved call to test live held-body precedence.
    "define available_externally void @live_held(ptr %j, ptr %b) #2 {\n"
    "  ret void\n"
    "}\n"
    "define internal void @live_held.fallback(ptr %j, ptr %b) #5 "
      "!pony.noalloc.checked_copy !2 {\n"
    "  call void %b() \"pony.recorded_call\"=\"m_dyn\"\n"
    "  ret void\n"
    "}\n"
    "define void @clean_cyc_helper(ptr %b) #1 {\n"
    "  call void @clean_cyc_helper(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @clean_cyc_target(ptr %j, ptr %b) #1 {\n"
    "  call void @clean_cyc_helper(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @after_rec_target(ptr %j, ptr %b) #1 {\n"
    "  call void @det_start(ptr %b, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define void @dyn_body_target(ptr %j, ptr %b) #1 {\n"
    "  call void %b() \"pony.recorded_call\"=\"m_dyn\"\n"
    "  ret void\n"
    "}\n"
    "define void @calls_unimp_gen(ptr %j, ptr %b) #1 {\n"
    "  call void @unimp_gen_decl(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @calls_detached_bad(ptr %j, ptr %b) #1 {\n"
    "  call void @detached_bad(ptr %j, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @cyc_vt(ptr %j, ptr %b) #8 {\n"
    "  call void %b() \"pony.recorded_call\"=\"m_dyn\"\n"
    "  ret void\n"
    "}\n"
    "define internal void @cyc_vt.noalloc_version(ptr %j, ptr %b) #4 "
      "!pony.noalloc.version !3 {\n"
    "  call void @det_start(ptr @cyc_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define void @recheck_d7(ptr %b) #1 { ret void }\n"
    "define void @recheck_d6(ptr %b) #1 {\n"
    "  call void @recheck_d7(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @recheck_d5(ptr %b) #1 {\n"
    "  call void @recheck_d6(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @recheck_d4(ptr %b) #1 {\n"
    "  call void @recheck_d5(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @recheck_d3(ptr %b) #1 {\n"
    "  call void @recheck_d4(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @recheck_d2(ptr %b) #1 {\n"
    "  call void @recheck_d3(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @recheck_held_d1(ptr %b) #2 {\n"
    "  call void @recheck_d2(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @recheck_vt(ptr %j, ptr %b) #8 {\n"
    "  call void %b() \"pony.recorded_call\"=\"m_dyn\"\n"
    "  ret void\n"
    "}\n"
    "define internal void @recheck_vt.noalloc_version(ptr %j, ptr %b) #4 "
      "!pony.noalloc.version !6 {\n"
    "  call void @det_start(ptr @recheck_inst, ptr %b) #6\n"
    "  call void @recheck_held_d1(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @det_start(ptr %j, ptr %b) #0 {\n"
    "  %d = load ptr, ptr %j, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_job\"\n"
    "  ret void\n"
    "}\n"
    "define void @wrapper_start(ptr %j, ptr %b) #0 {\n"
    "  call void @det_start(ptr %j, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define void @vol_start(ptr %j, ptr %b) #0 {\n"
    "  %d = load volatile ptr, ptr %j, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_job\"\n"
    "  ret void\n"
    "}\n"
    "define void @swap_start(ptr %j, ptr %other, ptr %b) #0 {\n"
    "  %d = load ptr, ptr %j, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_job\"\n"
    "  call void @swap_start(ptr %other, ptr %j, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @scalar_start(ptr %j, i64 %n) #0 {\n"
    "  %d = load ptr, ptr %j, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr null) \"pony.recorded_call\"=\"m_job\"\n"
    "  ret void\n"
    "}\n"
    "define void @zero_rec_start(ptr %j, ptr %b) #0 { ret void }\n"
    "define void @zero_rec_held_inline(ptr %j, ptr %b) #9 { ret void }\n"
    "define void @noinline_vt(ptr %b) #8 { ret void }\n"
    "define internal void @noinline_vt.noalloc_version(ptr %b) #4 "
      "!pony.noalloc.version !4 {\n"
    "  call void @det_start(ptr @clean_inst, ptr %b) #6\n"
    "  call void @det_start(ptr @detached_clean_inst, ptr %b) #6\n"
    "  call void @det_start(ptr @live_held_inst, ptr %b) #6\n"
    "  call void @wrapper_start(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "declare void @noinline_imp({ptr, i64}) #8\n"
    "define internal void @noinline_imp.copy({ptr, i64} %t) #4 "
      "!pony.noalloc.checked_copy !5 {\n"
    "  %p = extractvalue {ptr, i64} %t, 0\n"
    "  call void @det_start(ptr @clean_inst, ptr %p) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @noinline_helper.noalloc_copy(ptr %b) #4 {\n"
    "  call void @det_start(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define void @held_caller(ptr %b) #2 {\n"
    "  call void @det_start(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define void @local_noalloc_caller(ptr %b) #0 {\n"
    "  call void @det_start(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @clean_cyc_caller(ptr %b) #4 {\n"
    "  call void @det_start(ptr @clean_cyc_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @after_rec_caller(ptr %b) #4 {\n"
    "  call void @det_start(ptr @after_rec_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_dynamic(ptr %j, ptr %b) #4 {\n"
    "  call void @det_start(ptr %j, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_swap(ptr %other, ptr %b) #4 {\n"
    "  call void @swap_start(ptr @clean_inst, ptr %other, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_volatile(ptr %b) #4 {\n"
    "  call void @vol_start(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_ext_desc(ptr %b) #4 {\n"
    "  call void @det_start(ptr @ext_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_decl_target(ptr %b) #4 {\n"
    "  call void @det_start(ptr @decl_only_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_ffi_target(ptr %b) #4 {\n"
    "  call void @det_start(ptr @ffi_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_non_gen(ptr %b) #4 {\n"
    "  call void @det_start(ptr @non_gen_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_dyn_body(ptr %b) #4 {\n"
    "  call void @det_start(ptr @dyn_body_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_unimp_gen_call(ptr %b) #4 {\n"
    "  call void @det_start(ptr @unimp_call_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_det_bad_call(ptr %b) #4 {\n"
    "  call void @det_start(ptr @det_bad_call_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_scalar_only(i64 %n) #4 {\n"
    "  call void @scalar_start(ptr @clean_inst, i64 %n) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @strip_zero_recorded(ptr %b) #4 {\n"
    "  call void @zero_rec_start(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @strip_zero_rec_scalar(i64 %n) #4 {\n"
    "  call void @zero_rec_start(ptr @clean_inst, ptr null) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @strip_zero_rec_held_inline(ptr %b) #4 {\n"
    "  call void @zero_rec_held_inline(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { noinline noduplicate noipa \"pony.held_checked\"=\"\" "
      "\"pony.virtual_target\"=\"live_held\" \"pony.generated\" }\n"
    "attributes #4 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #5 = { \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #6 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n"
    "attributes #7 = { noinline \"pony.needs_ffi\" \"pony.generated\" }\n"
    "attributes #8 = { noinline \"pony.virtual_target\"=\"vt\" "
      "\"pony.generated\" }\n"
    "attributes #9 = { noinline \"pony.held_inline\" \"pony.noalloc\" "
      "\"pony.generated\" }\n"
    "!0 = !{ptr @detached_clean}\n"
    "!1 = !{ptr @detached_bad}\n"
    "!2 = !{ptr @live_held}\n"
    "!3 = !{ptr @cyc_vt}\n"
    "!4 = !{ptr @noinline_vt}\n"
    "!5 = !{ptr @noinline_imp}\n"
    "!6 = !{ptr @recheck_vt}\n");
  run_stages();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  EXPECT_FALSE(has_call("noinline_vt.noalloc_version", "det_start"));
  EXPECT_FALSE(has_call("noinline_vt.noalloc_version", "wrapper_start"));
  EXPECT_FALSE(has_call("noinline_imp.copy", "det_start"));
  EXPECT_FALSE(has_call("noinline_helper.noalloc_copy", "det_start"));
  EXPECT_FALSE(has_call("held_caller", "det_start"));
  EXPECT_FALSE(has_call("local_noalloc_caller", "det_start"));
  EXPECT_FALSE(has_call("cyc_vt.noalloc_version", "det_start"));
  EXPECT_FALSE(has_call("recheck_vt.noalloc_version", "recheck_held_d1"));
  EXPECT_FALSE(has_call("recheck_vt.noalloc_version", "det_start"));
  EXPECT_FALSE(has_call("clean_cyc_caller", "det_start"));
  EXPECT_FALSE(has_call("after_rec_caller", "det_start"));

  for(const char* caller : {"strip_zero_recorded", "strip_zero_rec_scalar"})
    EXPECT_FALSE(has_call(caller, "zero_rec_start")) << caller;

  EXPECT_TRUE(has_call("strip_zero_rec_held_inline", "zero_rec_held_inline"));
  EXPECT_FALSE(kept("strip_zero_rec_held_inline", "zero_rec_held_inline"));
  EXPECT_FALSE(
    has_tr_attr("strip_zero_rec_held_inline", "zero_rec_held_inline"));

  const std::pair<const char*, const char*> held_cases[] = {
    {"neg_dynamic", "det_start"},
    {"neg_swap", "swap_start"},
    {"neg_volatile", "vol_start"},
    {"neg_ext_desc", "det_start"},
    {"neg_decl_target", "det_start"},
    {"neg_ffi_target", "det_start"},
    {"neg_non_gen", "det_start"},
    {"neg_dyn_body", "det_start"},
    {"neg_unimp_gen_call", "det_start"},
    {"neg_det_bad_call", "det_start"},
    {"neg_scalar_only", "scalar_start"},
  };

  for(const auto& [caller, callee] : held_cases)
  {
    EXPECT_TRUE(has_call(caller, callee)) << caller;
    EXPECT_TRUE(kept(caller, callee)) << caller;
    EXPECT_TRUE(has_tr_attr(caller, callee)) << caller;
  }
}

TEST_P(HeldCheckedTargetsCallerTest, StaleStripAndForwardingEdges)
{
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "%Desc = type { ptr, ptr }\n"
    "%Obj = type { ptr }\n"
    "@llvm.compiler.used = appending global [1 x ptr] "
      "[ptr @imp_ni_noalloc_rec.copy], section \"llvm.metadata\"\n"
    "@clean_desc = available_externally constant %Desc "
      "{ ptr null, ptr @clean_target }\n"
    "@clean_inst = available_externally constant %Obj { ptr @clean_desc }\n"
    "@ni_step_desc = available_externally constant %Desc "
      "{ ptr null, ptr @ni_step }\n"
    "@ni_step_inst = available_externally constant %Obj { ptr @ni_step_desc }\n"
    "@held_step_desc = available_externally constant %Desc "
      "{ ptr null, ptr @held_step }\n"
    "@held_step_inst = available_externally constant %Obj "
      "{ ptr @held_step_desc }\n"
    "@nonviable_held_desc = available_externally constant %Desc "
      "{ ptr null, ptr @nonviable_held }\n"
    "@nonviable_held_inst = available_externally constant %Obj "
      "{ ptr @nonviable_held_desc }\n"
    "@unimp_noalloc_desc = available_externally constant %Desc "
      "{ ptr null, ptr @unimp_noalloc_decl }\n"
    "@unimp_noalloc_inst = available_externally constant %Obj "
      "{ ptr @unimp_noalloc_desc }\n"
    "@hop1_desc = available_externally constant %Desc "
      "{ ptr null, ptr @hop_step1 }\n"
    "@hop1_inst = available_externally constant %Obj { ptr @hop1_desc }\n"
    "@hop2_desc = available_externally constant %Desc "
      "{ ptr null, ptr @hop_step2 }\n"
    "@hop2_inst = available_externally constant %Obj { ptr @hop2_desc }\n"
    "@hop3_desc = available_externally constant %Desc "
      "{ ptr null, ptr @hop_step3 }\n"
    "@hop3_inst = available_externally constant %Obj { ptr @hop3_desc }\n"
    "@hop4_desc = available_externally constant %Desc "
      "{ ptr null, ptr @hop_step4 }\n"
    "@hop4_inst = available_externally constant %Obj { ptr @hop4_desc }\n"
    "@hop_leaf_desc = available_externally constant %Desc "
      "{ ptr null, ptr @hop_leaf }\n"
    "@hop_leaf_inst = available_externally constant %Obj "
      "{ ptr @hop_leaf_desc }\n"
    "@self_hop_desc = available_externally constant %Desc "
      "{ ptr null, ptr @self_hop }\n"
    "@self_hop_inst = available_externally constant %Obj "
      "{ ptr @self_hop_desc }\n"
    "@pair_objs = available_externally constant [2 x %Obj] "
      "[%Obj { ptr null }, %Obj { ptr @clean_desc }]\n"
    "@unbox_table = constant [1 x ptr] [ptr @unbox_wrap]\n"
    "@keep_all = constant [23 x ptr] "
      "[ptr @pos_stale_held, ptr @pos_stale_decl, "
      " ptr @pos_stale_mixed_canrun, ptr @neg_unbox_wrapper, "
      " ptr @pos_two_step_held, ptr @neg_two_step_noinline, "
      " ptr @pos_two_step_plain_helper, ptr @neg_nonviable_held_step, "
      " ptr @pos_tuple_insert, ptr @neg_tuple_overwrite, "
      " ptr @pos_unimp_noalloc_target, ptr @strip_noalloc_copy_only_rec, "
      " ptr @pos_local_noalloc_ni, ptr @pos_four_hop, ptr @neg_five_hop, "
      " ptr @neg_decl_noalloc_tr, ptr @pos_decl_noalloc_skip, "
      " ptr @pos_held_inline_root, ptr @strip_user_noinline_root, "
      " ptr @strip_inner_user_noinline, ptr @pos_alloc_beats_arg, "
      " ptr @pos_gep_freeze_cast, ptr @neg_indirect_tr]\n"
    "@after_rec_noalloc_desc = available_externally constant %Desc "
      "{ ptr null, ptr @after_rec_noalloc_target }\n"
    "@after_rec_noalloc_inst = available_externally constant %Obj "
      "{ ptr @after_rec_noalloc_desc }\n"
    "@after_rec_noalloc_2hop_desc = available_externally constant %Desc "
      "{ ptr null, ptr @after_rec_noalloc_2hop_target }\n"
    "@after_rec_noalloc_2hop_inst = available_externally constant %Obj "
      "{ ptr @after_rec_noalloc_2hop_desc }\n"
    "@keep_more = constant [15 x ptr] "
      "[ptr @neg_max_depth, ptr @pos_after_rec_noalloc, "
      " ptr @neg_after_rec_noalloc_two_hop, "
      " ptr @pos_indirect_tr_noalloc, ptr @pos_indirect_tr_user_ni, "
      " ptr @pos_indirect_tr_non_noalloc, ptr @neg_indirect_tr_decl_na, "
      " ptr @pos_inner_stale_tr, ptr @pos_diamond_memo, "
      " ptr @pos_const_direct_cycle, ptr @neg_self_devirt_cycle, "
      " ptr @pos_alloc_beats_arg_single, ptr @neg_stale_noalloc_no_canrun, "
      " ptr @neg_unbox_wrapper_noaddr, ptr @neg_repeat_held_step]\n"
    "declare void @stale_ext_decl(ptr) #1\n"
    "declare void @unimp_noalloc_decl(ptr, ptr) #0\n"
    "declare void @decl_noalloc_clean(ptr) #10\n"
    "declare void @decl_noalloc_plain(ptr, ptr) #0\n"
    "define available_externally void @clean_target(ptr %j, ptr %b) #1 {\n"
    "  ret void\n"
    "}\n"
    "define void @unbox_wrap(ptr %b) #1 {\n"
    "  call void @det_start(ptr %b, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @unbox_wrap_noaddr(ptr %b) #1 {\n"
    "  call void @det_start(ptr %b, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @stale_held_callee(ptr %b) #2 {\n"
    "  ret void\n"
    "}\n"
    "define void @det_start(ptr %j, ptr %b) #0 {\n"
    "  %f = freeze ptr %j\n"
    "  %bc = bitcast ptr %f to ptr\n"
    "  %d = load ptr, ptr %bc, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_job\"\n"
    "  ret void\n"
    "}\n"
    "define void @gep_det_start(ptr %j, ptr %b) #0 {\n"
    "  %bc = bitcast ptr %j to ptr\n"
    "  %d = load ptr, ptr %bc, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define void @gep_start(ptr %arr, ptr %b) #0 {\n"
    "  %elem = getelementptr inbounds %Obj, ptr %arr, i64 1\n"
    "  call void @gep_det_start(ptr %elem, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define void @two_step_start(ptr %s, ptr %op, ptr %b) #0 {\n"
    "  %d = load ptr, ptr %s, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %s, ptr %op, ptr %b) \"pony.recorded_call\"=\"m_s\"\n"
    "  ret void\n"
    "}\n"
    "define void @ni_step(ptr %s, ptr %op, ptr %b) #8 {\n"
    "  %d = load ptr, ptr %op, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %op, ptr %b) \"pony.recorded_call\"=\"m_op\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @held_step("
      "ptr %s, ptr %op, ptr %b) #2 {\n"
    "  %d = load ptr, ptr %op, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %op, ptr %b) \"pony.recorded_call\"=\"m_op\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @nonviable_held("
      "ptr %s, ptr %op, ptr %b) #2 {\n"
    "  %addr = select i1 true, ptr blockaddress(@nonviable_held, %go), "
      "ptr blockaddress(@nonviable_held, %go)\n"
    "  indirectbr ptr %addr, [label %go]\n"
    "go:\n"
    "  %d = load ptr, ptr %op, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %op, ptr %b) \"pony.recorded_call\"=\"m_op\"\n"
    "  ret void\n"
    "}\n"
    "define void @plain_helper(ptr %op, ptr %b) #1 {\n"
    "  %d = load ptr, ptr %op, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %op, ptr %b) \"pony.recorded_call\"=\"m_op\"\n"
    "  ret void\n"
    "}\n"
    "define void @plain_helper_start(ptr %op, ptr %b) #0 {\n"
    "  call void @plain_helper(ptr %op, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @tuple_det_start({ptr, ptr} %t) #0 {\n"
    "  %j = extractvalue {ptr, ptr} %t, 0\n"
    "  %b = extractvalue {ptr, ptr} %t, 1\n"
    "  %d = load ptr, ptr %j, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_job\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @imp_ni_noalloc_rec(ptr %b) #10 {\n"
    "  ret void\n"
    "}\n"
    "define internal void @imp_ni_noalloc_rec.copy(ptr %b) #4 "
      "!pony.noalloc.checked_copy !0 {\n"
    "  call void @clean_target(ptr @clean_inst, ptr %b) "
      "\"pony.recorded_call\"=\"m_job\"\n"
    "  ret void\n"
    "}\n"
    "define void @local_noalloc_ni(ptr %b) #10 {\n"
    "  call void %b() \"pony.recorded_call\"=\"m_dyn\"\n"
    "  ret void\n"
    "}\n"
    "define void @start_copy_only_rec(ptr %b) #0 {\n"
    "  call void @imp_ni_noalloc_rec(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @start_local_noalloc_ni(ptr %j, ptr %b) #0 {\n"
    "  call void @local_noalloc_ni(ptr %b)\n"
    "  call void @clean_target(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @hop_leaf("
      "ptr %a, ptr %b, ptr %c, ptr %d, ptr %e, ptr %x) #2 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @hop_step1("
      "ptr %a, ptr %b, ptr %c, ptr %d, ptr %e, ptr %x) #2 {\n"
    "  %desc = load ptr, ptr %a, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %desc, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %b, ptr %c, ptr %d, ptr %e, ptr null, ptr %x) "
      "\"pony.recorded_call\"=\"m_hop\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @hop_step2("
      "ptr %a, ptr %b, ptr %c, ptr %d, ptr %e, ptr %x) #2 {\n"
    "  %desc = load ptr, ptr %a, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %desc, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %b, ptr %c, ptr %d, ptr %e, ptr null, ptr %x) "
      "\"pony.recorded_call\"=\"m_hop\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @hop_step3("
      "ptr %a, ptr %b, ptr %c, ptr %d, ptr %e, ptr %x) #2 {\n"
    "  %desc = load ptr, ptr %a, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %desc, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %b, ptr %c, ptr %d, ptr %e, ptr null, ptr %x) "
      "\"pony.recorded_call\"=\"m_hop\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @hop_step4("
      "ptr %a, ptr %b, ptr %c, ptr %d, ptr %e, ptr %x) #2 {\n"
    "  %desc = load ptr, ptr %a, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %desc, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %b, ptr %c, ptr %d, ptr %e, ptr null, ptr %x) "
      "\"pony.recorded_call\"=\"m_hop\"\n"
    "  ret void\n"
    "}\n"
    "define void @hop_start("
      "ptr %a, ptr %b, ptr %c, ptr %d, ptr %e, ptr %x) #0 {\n"
    "  %desc = load ptr, ptr %a, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %desc, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %b, ptr %c, ptr %d, ptr %e, ptr null, ptr %x) "
      "\"pony.recorded_call\"=\"m_hop\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @self_hop(ptr %s, ptr %b) #2 {\n"
    "  %desc = load ptr, ptr %s, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %desc, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %s, ptr %b) \"pony.recorded_call\"=\"m_sh\"\n"
    "  ret void\n"
    "}\n"
    "define void @self_hop_start(ptr %s, ptr %b) #0 {\n"
    "  %desc = load ptr, ptr %s, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %desc, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %s, ptr %b) \"pony.recorded_call\"=\"m_sh\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @const_cyc_helper(ptr %j, ptr %b) #2 {\n"
    "  call void @const_cyc_helper(ptr %j, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @const_cyc_start(ptr %j, ptr %b) #0 {\n"
    "  call void @clean_target(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_j\"\n"
    "  call void @const_cyc_helper(ptr %j, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @diamond_mid(ptr %j, ptr %b) #1 {\n"
    "  call void @clean_target(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define void @diamond_start(ptr %j, ptr %b) #0 {\n"
    "  call void @diamond_mid(ptr %j, ptr %b)\n"
    "  call void @diamond_mid(ptr %j, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @inner_stale_start("
      "ptr %j, ptr %b) #0 {\n"
    "  call void @held_step(ptr @held_step_inst, ptr @clean_inst, ptr %b) #9\n"
    "  call void @clean_target(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define void @start_decl_noalloc_tr(ptr %b) #0 {\n"
    "  call void @decl_noalloc_plain(ptr @clean_inst, ptr %b) #6\n"
    "  call void @clean_target(ptr @clean_inst, ptr %b) "
      "\"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define void @start_decl_noalloc_skip(ptr %b) #0 {\n"
    "  call void @decl_noalloc_clean(ptr %b)\n"
    "  call void @clean_target(ptr @clean_inst, ptr %b) "
      "\"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define void @held_inline_start(ptr %j, ptr %b) #11 {\n"
    "  call void @clean_target(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define void @user_noinline_start(ptr %j, ptr %b) #10 {\n"
    "  call void @clean_target(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @inner_user_ni_start("
      "ptr %j, ptr %b) #0 {\n"
    "  call void @user_noinline_start(ptr %j, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define void @indirect_tr_start(ptr %fn, ptr %b) #0 {\n"
    "  call void @clean_target(ptr @clean_inst, ptr %b) "
      "\"pony.recorded_call\"=\"m_j\"\n"
    "  call void %fn(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define void @indirect_tr_eval(ptr %fn, ptr %j, ptr %b) #0 {\n"
    "  call void %fn(ptr %j, ptr %b) #12\n"
    "  ret void\n"
    "}\n"
    "define void @d8(ptr %b) #1 {\n"
    "  call void @clean_target(ptr @clean_inst, ptr %b) "
      "\"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define void @d7(ptr %b) #1 { call void @d8(ptr %b)\n ret void }\n"
    "define void @d6(ptr %b) #1 { call void @d7(ptr %b)\n ret void }\n"
    "define void @d5(ptr %b) #1 { call void @d6(ptr %b)\n ret void }\n"
    "define void @d4(ptr %b) #1 { call void @d5(ptr %b)\n ret void }\n"
    "define void @d3(ptr %b) #1 { call void @d4(ptr %b)\n ret void }\n"
    "define void @d2(ptr %b) #1 { call void @d3(ptr %b)\n ret void }\n"
    "define void @d1(ptr %b) #1 { call void @d2(ptr %b)\n ret void }\n"
    "define void @depth_start(ptr %b) #0 { call void @d1(ptr %b)\n ret void }\n"
    "define available_externally void @after_rec_noalloc_target("
      "ptr %j, ptr %b) #1 {\n"
    "  call void @det_start(ptr @clean_inst, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @after_rec_noalloc_2hop_target("
      "ptr %j, ptr %b) #1 {\n"
    "  call void @two_step_start(ptr @held_step_inst, ptr @clean_inst, "
      "ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_stale_held(ptr %b) #4 {\n"
    "  call void @stale_held_callee(ptr %b) #9\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_stale_decl(ptr %b) #4 {\n"
    "  call void @stale_ext_decl(ptr %b) #9\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_stale_mixed_canrun(ptr %b) #4 {\n"
    "  call void @stale_ext_decl(ptr %b) #12\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_stale_noalloc_no_canrun(ptr %b) #4 {\n"
    "  call void @stale_ext_decl(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_unbox_wrapper(ptr %b) #4 {\n"
    "  call void @unbox_wrap(ptr %b) #12\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_unbox_wrapper_noaddr(ptr %b) #4 {\n"
    "  call void @unbox_wrap_noaddr(ptr %b) #12\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_two_step_held(ptr %b) #4 {\n"
    "  call void @two_step_start(ptr @held_step_inst, ptr @clean_inst, "
      "ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_two_step_noinline(ptr %b) #4 {\n"
    "  call void @two_step_start(ptr @ni_step_inst, ptr @clean_inst, "
      "ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_two_step_plain_helper(ptr %b) #4 {\n"
    "  call void @plain_helper_start(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_nonviable_held_step(ptr %b) #4 {\n"
    "  call void @two_step_start(ptr @nonviable_held_inst, ptr @clean_inst, "
      "ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_tuple_insert(ptr %b) #4 {\n"
    "  %t0 = insertvalue {ptr, ptr} poison, ptr @clean_inst, 0\n"
    "  %t1 = insertvalue {ptr, ptr} %t0, ptr %b, 1\n"
    "  call void @tuple_det_start({ptr, ptr} %t1) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_tuple_overwrite(ptr %b) #4 {\n"
    "  %t0 = insertvalue {ptr, ptr} poison, ptr @clean_inst, 0\n"
    "  %t1 = insertvalue {ptr, ptr} %t0, ptr %b, 0\n"
    "  call void @tuple_det_start({ptr, ptr} %t1) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_unimp_noalloc_target(ptr %b) #4 {\n"
    "  call void @det_start(ptr @unimp_noalloc_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @strip_noalloc_copy_only_rec(ptr %b) #4 {\n"
    "  call void @start_copy_only_rec(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_local_noalloc_ni(ptr %b) #4 {\n"
    "  call void @start_local_noalloc_ni(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_four_hop(ptr %b) #4 {\n"
    "  call void @hop_start(ptr @hop1_inst, ptr @hop2_inst, ptr @hop3_inst, "
      "ptr @hop_leaf_inst, ptr null, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_five_hop(ptr %b) #4 {\n"
    "  call void @hop_start(ptr @hop1_inst, ptr @hop2_inst, ptr @hop3_inst, "
      "ptr @hop4_inst, ptr @hop_leaf_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_repeat_held_step(ptr %b) #4 {\n"
    "  call void @hop_start(ptr @hop1_inst, ptr @hop1_inst, "
      "ptr @hop_leaf_inst, ptr null, ptr null, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_decl_noalloc_tr(ptr %b) #4 {\n"
    "  call void @start_decl_noalloc_tr(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_decl_noalloc_skip(ptr %b) #4 {\n"
    "  call void @start_decl_noalloc_skip(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_held_inline_root(ptr %b) #4 {\n"
    "  call void @held_inline_start(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @strip_user_noinline_root(ptr %b) #4 {\n"
    "  call void @user_noinline_start(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @strip_inner_user_noinline(ptr %b) #4 {\n"
    "  call void @inner_user_ni_start(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_alloc_beats_arg(ptr %ctx, ptr %dyn_j) #4 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @det_start(ptr %dyn_j, ptr %p) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_alloc_beats_arg_single("
      "i1 %cond, ptr %ctx, ptr %b) #4 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  %sel = select i1 %cond, ptr %p, ptr %b\n"
    "  call void @det_start(ptr %b, ptr %sel) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_gep_freeze_cast(ptr %b) #4 {\n"
    "  call void @gep_start(ptr @pair_objs, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_indirect_tr(ptr %fn, ptr %b) #4 {\n"
    "  call void @indirect_tr_start(ptr %fn, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_indirect_tr_noalloc(ptr %b) #4 {\n"
    "  call void @indirect_tr_eval(ptr @det_start, ptr @clean_inst, "
      "ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_indirect_tr_user_ni(ptr %b) #4 {\n"
    "  call void @indirect_tr_eval(ptr @user_noinline_start, "
      "ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_indirect_tr_non_noalloc(ptr %b) #4 {\n"
    "  call void @indirect_tr_eval(ptr @clean_target, ptr @clean_inst, "
      "ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_indirect_tr_decl_na(ptr %b) #4 {\n"
    "  call void @indirect_tr_eval(ptr @decl_noalloc_plain, "
      "ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_inner_stale_tr(ptr %b) #4 {\n"
    "  call void @inner_stale_start(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_diamond_memo(ptr %b) #4 {\n"
    "  call void @diamond_start(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_const_direct_cycle(ptr %b) #4 {\n"
    "  call void @const_cyc_start(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_self_devirt_cycle(ptr %b) #4 {\n"
    "  call void @self_hop_start(ptr @self_hop_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_max_depth(ptr %b) #4 {\n"
    "  call void @depth_start(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_after_rec_noalloc(ptr %b) #4 {\n"
    "  call void @det_start(ptr @after_rec_noalloc_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_after_rec_noalloc_two_hop(ptr %b) #4 {\n"
    "  call void @det_start(ptr @after_rec_noalloc_2hop_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { noinline noduplicate noipa \"pony.held_checked\"=\"\" "
      "\"pony.virtual_target\"=\"vt\" \"pony.generated\" }\n"
    "attributes #4 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #6 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n"
    "attributes #8 = { noinline \"pony.virtual_target\"=\"vt\" "
      "\"pony.generated\" }\n"
    "attributes #9 = { noinline \"pony.target_reach_noinline\" }\n"
    "attributes #10 = { noinline \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #11 = { noinline \"pony.held_inline\" \"pony.noalloc\" "
      "\"pony.generated\" }\n"
    "attributes #12 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" \"pony.can_run_noalloc\" }\n"
    "!0 = !{ptr @imp_ni_noalloc_rec}\n");
  run_stages();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  EXPECT_FALSE(has_call("pos_stale_held", "stale_held_callee"));

  const std::pair<const char*, const char*> strip_only_cases[] = {
    {"pos_stale_decl", "stale_ext_decl"},
    {"pos_stale_mixed_canrun", "stale_ext_decl"},
    {"strip_user_noinline_root", "user_noinline_start"},
  };

  for(const auto& [caller, callee] : strip_only_cases)
  {
    EXPECT_TRUE(has_call(caller, callee)) << caller;
    EXPECT_FALSE(kept(caller, callee)) << caller;
    EXPECT_FALSE(has_tr_attr(caller, callee)) << caller;
  }

  EXPECT_FALSE(has_call("strip_inner_user_noinline", "inner_user_ni_start"));
  EXPECT_TRUE(has_call("strip_inner_user_noinline", "user_noinline_start"));
  EXPECT_FALSE(kept("strip_inner_user_noinline", "user_noinline_start"));
  EXPECT_FALSE(has_tr_attr("strip_inner_user_noinline", "user_noinline_start"));
  EXPECT_FALSE(has_call("strip_noalloc_copy_only_rec", "start_copy_only_rec"));
  EXPECT_TRUE(has_call("strip_noalloc_copy_only_rec", "imp_ni_noalloc_rec"));

  EXPECT_FALSE(has_call("pos_two_step_held", "two_step_start"));
  // Only the second stage inlines plain_helper.
  EXPECT_EQ(!GetParam(),
    has_call("pos_two_step_plain_helper", "plain_helper_start"));
  EXPECT_FALSE(has_call("pos_two_step_plain_helper", "plain_helper"));
  EXPECT_EQ(GetParam(),
    has_call("pos_two_step_plain_helper", "clean_target"));
  EXPECT_FALSE(has_call("pos_tuple_insert", "tuple_det_start"));
  EXPECT_FALSE(has_call("pos_unimp_noalloc_target", "det_start"));
  EXPECT_FALSE(has_call("pos_local_noalloc_ni", "start_local_noalloc_ni"));
  EXPECT_FALSE(has_call("pos_four_hop", "hop_start"));
  EXPECT_FALSE(has_call("pos_decl_noalloc_skip", "start_decl_noalloc_skip"));
  EXPECT_FALSE(has_call("pos_held_inline_root", "held_inline_start"));
  EXPECT_FALSE(has_call("pos_alloc_beats_arg", "det_start"));
  EXPECT_FALSE(has_call("pos_alloc_beats_arg_single", "det_start"));
  EXPECT_FALSE(has_call("pos_gep_freeze_cast", "gep_start"));
  EXPECT_FALSE(has_call("pos_after_rec_noalloc", "det_start"));
  EXPECT_FALSE(has_call("pos_indirect_tr_noalloc", "indirect_tr_eval"));
  EXPECT_FALSE(has_call("pos_indirect_tr_user_ni", "indirect_tr_eval"));
  EXPECT_FALSE(has_call("pos_indirect_tr_non_noalloc", "indirect_tr_eval"));
  EXPECT_FALSE(has_call("pos_inner_stale_tr", "inner_stale_start"));
  EXPECT_FALSE(has_call("pos_diamond_memo", "diamond_start"));
  EXPECT_FALSE(has_call("pos_const_direct_cycle", "const_cyc_start"));

  const std::pair<const char*, const char*> held_cases[] = {
    {"neg_stale_noalloc_no_canrun", "stale_ext_decl"},
    {"neg_unbox_wrapper", "unbox_wrap"},
    {"neg_unbox_wrapper_noaddr", "unbox_wrap_noaddr"},
    {"neg_two_step_noinline", "two_step_start"},
    {"neg_nonviable_held_step", "two_step_start"},
    {"neg_tuple_overwrite", "tuple_det_start"},
    {"neg_five_hop", "hop_start"},
    {"neg_decl_noalloc_tr", "start_decl_noalloc_tr"},
    {"neg_indirect_tr", "indirect_tr_start"},
    {"neg_indirect_tr_decl_na", "indirect_tr_eval"},
    {"neg_self_devirt_cycle", "self_hop_start"},
    {"neg_max_depth", "depth_start"},
    {"neg_after_rec_noalloc_two_hop", "det_start"},
    {"neg_repeat_held_step", "hop_start"},
  };

  for(const auto& [caller, callee] : held_cases)
  {
    EXPECT_TRUE(has_call(caller, callee)) << caller;
    EXPECT_TRUE(kept(caller, callee)) << caller;
    EXPECT_TRUE(has_tr_attr(caller, callee)) << caller;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsFollowsKnownBranches)
{
  // Each start function gets a descriptor in a different way and makes a
  // recorded call through it.
  parse(
    "%Desc = type { ptr, ptr }\n"
    "%Obj = type { ptr }\n"
    "@one_desc = available_externally constant %Desc { ptr null, ptr "
      "@one_target }\n"
    "@one_inst = available_externally constant %Obj { ptr @one_desc }\n"
    "@two_desc = available_externally constant %Desc { ptr null, ptr "
      "@two_target }\n"
    "@two_inst = available_externally constant %Obj { ptr @two_desc }\n"
    "@num_desc = available_externally constant %Desc { ptr null, ptr "
      "@num_target }\n"
    "@keep = constant [12 x ptr] [ptr @tag_object, ptr @tag_number, ptr "
      "@tag_unknown, ptr @switch_object, ptr @switch_case, "
      "ptr @switch_default, ptr "
      "@select_known, ptr @select_unknown, ptr @agree, ptr @disagree, ptr "
      "@loop, ptr @leaf]\n"
    "define available_externally void @one_target(ptr %t, ptr %b) #3 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @two_target(ptr %t, ptr %b) #3 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @num_target(ptr %t, ptr %b) #3 {\n"
    "  ret void\n"
    "}\n"
    "define void @tag_start(ptr %t, ptr %b) #0 {\n"
    "  %tagged = icmp slt ptr %t, null\n"
    "  br i1 %tagged, label %number, label %object\n"
    "number:\n"
    "  br label %merge\n"
    "object:\n"
    "  %od = load ptr, ptr %t, align 8\n"
    "  br label %merge\n"
    "merge:\n"
    "  %d = phi ptr [ @num_desc, %number ], [ %od, %object ]\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %t, ptr %b) \"pony.recorded_call\"=\"m\"\n"
    "  ret void\n"
    "}\n"
    "define void @switch_start(ptr %t, ptr %b) #0 {\n"
    "  %tagged = icmp slt ptr %t, null\n"
    "  br i1 %tagged, label %number, label %object\n"
    "number:\n"
    "  %bits = ptrtoint ptr %t to i64\n"
    "  %high = lshr i64 %bits, 48\n"
    "  %id = and i64 %high, 32767\n"
    "  switch i64 %id, label %num_a [ i64 5, label %num_b ]\n"
    "num_a:\n"
    "  br label %num_merge\n"
    "num_b:\n"
    "  br label %num_merge\n"
    "num_merge:\n"
    "  %nd = phi ptr [ @num_desc, %num_a ], [ @two_desc, %num_b ]\n"
    "  br label %merge\n"
    "object:\n"
    "  %od = load ptr, ptr %t, align 8\n"
    "  br label %merge\n"
    "merge:\n"
    "  %d = phi ptr [ %nd, %num_merge ], [ %od, %object ]\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %t, ptr %b) \"pony.recorded_call\"=\"m\"\n"
    "  ret void\n"
    "}\n"
    "define void @select_start(ptr %t, ptr %k, ptr %b) #0 {\n"
    "  %is_null = icmp eq ptr %k, null\n"
    "  %d = select i1 %is_null, ptr @two_desc, ptr @one_desc\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %t, ptr %b) \"pony.recorded_call\"=\"m\"\n"
    "  ret void\n"
    "}\n"
    "define void @agree_start(ptr %t, i1 %c, ptr %b) #0 {\n"
    "  br i1 %c, label %x, label %y\n"
    "x:\n"
    "  %xd = load ptr, ptr %t, align 8\n"
    "  br label %merge\n"
    "y:\n"
    "  %yd = load ptr, ptr %t, align 8\n"
    "  br label %merge\n"
    "merge:\n"
    "  %d = phi ptr [ %xd, %x ], [ %yd, %y ]\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %t, ptr %b) \"pony.recorded_call\"=\"m\"\n"
    "  ret void\n"
    "}\n"
    "define void @disagree_start(ptr %t, i1 %c, ptr %b) #0 {\n"
    "  br i1 %c, label %x, label %y\n"
    "x:\n"
    "  %xd = load ptr, ptr %t, align 8\n"
    "  br label %merge\n"
    "y:\n"
    "  br label %merge\n"
    "merge:\n"
    "  %d = phi ptr [ %xd, %x ], [ @two_desc, %y ]\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %t, ptr %b) \"pony.recorded_call\"=\"m\"\n"
    "  ret void\n"
    "}\n"
    "define void @loop_start(ptr %t, i1 %c, ptr %b) #0 {\n"
    "entry:\n"
    "  %od = load ptr, ptr %t, align 8\n"
    "  br label %loop\n"
    "loop:\n"
    "  %d = phi ptr [ %od, %entry ], [ @two_desc, %loop ]\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %t, ptr %b) \"pony.recorded_call\"=\"m\"\n"
    "  br i1 %c, label %loop, label %done\n"
    "done:\n"
    "  ret void\n"
    "}\n"
    "define void @leaf_helper(ptr %t, ptr %b) #3 {\n"
    "  ret void\n"
    "}\n"
    "define void @leaf_start(ptr %p, ptr %b) #0 {\n"
    "  %tagged = icmp slt ptr %p, null\n"
    "  %t = select i1 %tagged, ptr @two_inst, ptr @one_inst\n"
    "  call void @leaf_helper(ptr %t, ptr %b)\n"
    "  %d = load ptr, ptr %t, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %t, ptr %b) \"pony.recorded_call\"=\"m\"\n"
    "  ret void\n"
    "}\n"
    "define internal void @tag_object(ptr %b) #1 {\n"
    "  call void @tag_start(ptr @one_inst, ptr %b) #2\n"
    "  ret void\n"
    "}\n"
    "define internal void @tag_number(ptr %b) #1 {\n"
    "  call void @tag_start("
      "ptr inttoptr (i64 -9221683186994511872 to ptr), ptr %b) #2\n"
    "  ret void\n"
    "}\n"
    "define internal void @tag_unknown(ptr %u, ptr %b) #1 {\n"
    "  call void @tag_start(ptr %u, ptr %b) #2\n"
    "  ret void\n"
    "}\n"
    "define internal void @switch_object(ptr %b) #1 {\n"
    "  call void @switch_start(ptr @one_inst, ptr %b) #2\n"
    "  ret void\n"
    "}\n"
    "define internal void @switch_default(ptr %b) #1 {\n"
    "  call void @switch_start("
      "ptr inttoptr (i64 -9221683186994511872 to ptr), ptr %b) #2\n"
    "  ret void\n"
    "}\n"
    "define internal void @switch_case(ptr %b) #1 {\n"
    "  call void @switch_start("
      "ptr inttoptr (i64 -9221964661971222528 to ptr), ptr %b) #2\n"
    "  ret void\n"
    "}\n"
    "define internal void @select_known(ptr %b) #1 {\n"
    "  call void @select_start(ptr @one_inst, ptr @one_inst, ptr %b) #2\n"
    "  ret void\n"
    "}\n"
    "define internal void @select_unknown(ptr %u, ptr %b) #1 {\n"
    "  call void @select_start(ptr @one_inst, ptr %u, ptr %b) #2\n"
    "  ret void\n"
    "}\n"
    "define internal void @agree(i1 %c, ptr %b) #1 {\n"
    "  call void @agree_start(ptr @one_inst, i1 %c, ptr %b) #2\n"
    "  ret void\n"
    "}\n"
    "define internal void @disagree(i1 %c, ptr %b) #1 {\n"
    "  call void @disagree_start(ptr @one_inst, i1 %c, ptr %b) #2\n"
    "  ret void\n"
    "}\n"
    "define internal void @loop(i1 %c, ptr %b) #1 {\n"
    "  call void @loop_start(ptr @one_inst, i1 %c, ptr %b) #2\n"
    "  ret void\n"
    "}\n"
    "define internal void @leaf(ptr %b) #1 {\n"
    "  call void @leaf_start(ptr @one_inst, ptr %b) #2\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #2 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n"
    "attributes #3 = { \"pony.generated\" }\n");
  run_inline_held();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  const std::tuple<const char*, const char*, const char*> resolved_cases[] = {
    {"tag_object", "tag_start", "one_target"},
    {"tag_number", "tag_start", "num_target"},
    {"switch_object", "switch_start", "one_target"},
    {"switch_default", "switch_start", "num_target"},
    {"switch_case", "switch_start", "two_target"},
    {"select_known", "select_start", "one_target"},
    {"agree", "agree_start", "one_target"},
    {"leaf", "leaf_start", "one_target"},
  };

  for(const auto& [caller, start, target] : resolved_cases)
  {
    EXPECT_FALSE(has_call(caller, start)) << caller;

    for(const char* other : {"one_target", "two_target", "num_target"})
      EXPECT_EQ(std::string(other) == target, has_call(caller, other))
        << caller << " " << other;
  }

  // leaf_helper makes no call that a constant could resolve.
  EXPECT_TRUE(has_call("leaf", "leaf_helper"));

  const std::pair<const char*, const char*> held_cases[] = {
    {"tag_unknown", "tag_start"},
    {"select_unknown", "select_start"},
    {"disagree", "disagree_start"},
    {"loop", "loop_start"},
  };

  for(const auto& [caller, start] : held_cases)
  {
    EXPECT_TRUE(has_call(caller, start)) << caller;
    EXPECT_TRUE(has_tr_attr(caller, start)) << caller;
  }
}

// Two objects, each with a method in slot 1 of its descriptor, for the tests of
// calls whose receiver is known. The tests define @caller.
static const char* const KNOWN_RECEIVER_IR =
  "%Desc = type { ptr, ptr }\n"
  "%Obj = type { ptr }\n"
  "@one_desc = available_externally constant %Desc "
    "{ ptr null, ptr @one_target }\n"
  "@one_inst = available_externally constant %Obj { ptr @one_desc }\n"
  "@two_desc = available_externally constant %Desc "
    "{ ptr null, ptr @two_target }\n"
  "@two_inst = available_externally constant %Obj { ptr @two_desc }\n"
  "@keep = constant [1 x ptr] [ptr @caller]\n"
  "declare ptr @pony_alloc_small(ptr, i32)\n"
  "define available_externally void @one_target(ptr %t, ptr %b) #3 {\n"
  "  ret void\n"
  "}\n"
  "define available_externally void @two_target(ptr %t, ptr %b) #3 {\n"
  "  ret void\n"
  "}\n"
  // The first stage doesn't find the target of this call. The second stage does,
  // but only for a known %p.
  "define available_externally void @choose(ptr %p, ptr %b) #3 {\n"
  "  %tagged = icmp slt ptr %p, null\n"
  "  %t = select i1 %tagged, ptr @two_inst, ptr @one_inst\n"
  "  %d = load ptr, ptr %t, align 8\n"
  "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
  "  %fn = load ptr, ptr %slot, align 8\n"
  "  call void %fn(ptr %t, ptr %b) \"pony.noalloc\"\n"
  "  ret void\n"
  "}\n"
  "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
  "attributes #1 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
  "attributes #2 = { noinline \"pony.target_reach_noinline\" "
    "\"pony.noalloc\" }\n"
  "attributes #3 = { \"pony.generated\" }\n"
  "attributes #4 = { noinline noduplicate noipa \"pony.held_checked\"=\"\" "
    "\"pony.virtual_target\"=\"vt\" \"pony.generated\" }\n"
  "attributes #5 = { \"pony.virtual_target\"=\"vt\" \"pony.generated\" }\n"
  "attributes #6 = { noinline \"pony.target_reach_noinline\" "
    "\"pony.noalloc\" \"pony.can_run_noalloc\" }\n";

// Calls the method of %`object` with %b.
static std::string call_method(const std::string& object,
  const std::string& attrs)
{
  return "  %d = load ptr, ptr %" + object + ", align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %" + object + ", ptr %b) " + attrs + "\n";
}

static std::string padding(int instructions)
{
  std::string ir;

  for(int i = 0; i < instructions; i++)
    ir += "  %x" + std::to_string(i) + " = load volatile i64, ptr %b\n";

  return ir;
}

// Code that only the second stage changes. It uses no parameters of the
// function that contains it, and it doesn't stop the analysis of that
// function's callers.
static std::string second_stage_change()
{
  return "  %n = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  call void @choose(ptr @one_inst, ptr %n)\n";
}

// Objects @inst0 to @inst`count - 1` with the same descriptor as @one_inst.
static std::string one_insts(int count)
{
  std::string ir;

  for(int i = 0; i < count; i++)
    ir += "@inst" + std::to_string(i) +
      " = available_externally constant %Obj { ptr @one_desc }\n";

  return ir;
}

// Blocks %b0 to %b`count`, each of which goes to the next. The last one has no
// terminator.
static std::string block_chain(int count)
{
  std::string ir;

  for(int i = 0; i < count; i++)
    ir += "b" + std::to_string(i) + ":\n  br label %b" +
      std::to_string(i + 1) + "\n";

  return ir + "b" + std::to_string(count) + ":\n";
}

TEST_F(NoAllocIRTest, FoldTagTestsFindsTarget)
{
  // The merge point of a tag test can be the operand of the next one. The
  // second test can't fold while %b, which might be a tagged number, is an
  // input of %o. Folding the first test removes that input.
  const char* body =
    "define void @caller(ptr %b) {\n"
    "entry:\n"
    "  %c = icmp slt ptr @one_inst, null\n"
    "  br i1 %c, label %number, label %object\n"
    "number:\n"
    "  br label %object\n"
    "object:\n"
    "  %o = phi ptr [ %b, %number ], [ @one_inst, %entry ]\n"
    "  %c2 = icmp slt ptr %o, null\n"
    "  %t = select i1 %c2, ptr @two_inst, ptr %o\n";
  parse((std::string(KNOWN_RECEIVER_IR) + body + call_method("t", "") +
    "  ret void\n"
    "}\n").c_str());
  run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(has_call("caller", "one_target"));
  EXPECT_EQ(module->getFunction("caller")->size(), 1u);
}

TEST_F(NoAllocIRTest, FoldTagTestsOfConstantInteger)
{
  // If codegen tests the tag of a constant, InstCombine compares an integer.
  parse(
    "@g = external global ptr\n"
    "define i1 @f() {\n"
    "  %c = icmp slt i64 ptrtoint (ptr @g to i64), 0\n"
    "  ret i1 %c\n"
    "}\n");
  run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
  EXPECT_TRUE(llvm::isa<llvm::ReturnInst>(
    module->getFunction("f")->getEntryBlock().front()));
}

TEST_F(NoAllocIRTest, FoldTagTestsOfNewObject)
{
  // HeapToStack may already have moved the object to the stack.
  for(const char* object :
    {"call ptr @pony_alloc_small(ptr null, i32 0)", "alloca ptr, align 8"})
  {
    parse((std::string("declare ptr @pony_alloc_small(ptr, i32)\n"
      "define i1 @f() {\n"
      "  %o = ") + object + "\n"
      "  %c = icmp slt ptr %o, null\n"
      "  ret i1 %c\n"
      "}\n").c_str());
    run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
    auto* ret = llvm::cast<llvm::ReturnInst>(
      module->getFunction("f")->getEntryBlock().getTerminator());
    EXPECT_TRUE(llvm::isa<llvm::Constant>(ret->getReturnValue())) << object;
  }
}

TEST_F(NoAllocIRTest, FoldTagTestsKeepsOtherComparisons)
{
  // Only the address of a global or a new object on a 64-bit target is known to
  // have a clear tag bit. A tagged number has it set.
  const std::pair<const char*, const char*> cases[] = {
    {"p:64:64", "slt ptr %p, null"},
    {"p:64:64", "slt ptr getelementptr (i8, ptr @g, i64 8), null"},
    {"p:32:32", "slt i64 ptrtoint (ptr @g to i64), 0"},
    {"p:64:64", "slt i32 ptrtoint (ptr @g to i32), 0"},
    {"p:64:64", "slt ptr inttoptr (i64 -8 to ptr), null"},
    {"p:64:64", "slt ptr @g, inttoptr (i64 8 to ptr)"},
    {"p:64:64", "sgt ptr @g, null"},
    {"p:64:64", "ult ptr @g, inttoptr (i64 8 to ptr)"},
    {"p:32:32", "slt ptr @g, null"},
  };

  for(const auto& [layout, comparison] : cases)
  {
    parse((std::string("target datalayout = \"") + layout + "\"\n"
      "@g = external global ptr\n"
      "define i1 @f(ptr %p) {\n"
      "  %c = icmp " + comparison + "\n"
      "  ret i1 %c\n"
      "}\n").c_str());
    run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
    EXPECT_TRUE(llvm::isa<llvm::ICmpInst>(
      module->getFunction("f")->getEntryBlock().front()))
      << layout << " " << comparison;
  }
}

TEST_F(NoAllocIRTest, FoldTagTestsOfNewObjectsDescriptor)
{
  // The loads are in a different block from the stores. HeapToStack may already
  // have moved the object to the stack. The object at offset 16 is embedded.
  for(const char* object :
    {"call ptr @pony_alloc_small(ptr null, i32 0)", "alloca i8, i64 32"})
  {
    parse((std::string("target datalayout = \"p:64:64\"\n"
      "@desc = external constant ptr, !pony.descriptor !0\n"
      "@embed_desc = external constant ptr, !pony.descriptor !0\n"
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "define ptr @f(i1 %c) {\n"
      "  %o = ") + object + "\n"
      "  store volatile ptr @desc, ptr %o\n"
      "  %s = getelementptr inbounds i8, ptr %o, i64 16\n"
      "  store volatile ptr @embed_desc, ptr %s\n"
      "  br i1 %c, label %outer, label %embedded\n"
      "outer:\n"
      "  %d = load ptr, ptr %o\n"
      "  ret ptr %d\n"
      "embedded:\n"
      "  %a = getelementptr inbounds i8, ptr %o, i64 8\n"
      "  %e = getelementptr inbounds i8, ptr %a, i64 8\n"
      "  %t = icmp slt ptr %e, null\n"
      "  %ed = load ptr, ptr %e\n"
      "  %r = select i1 %t, ptr null, ptr %ed\n"
      "  ret ptr %r\n"
      "}\n"
      "!0 = !{}\n").c_str());
    run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_EQ(count_loads("f"), 0u) << object;

    // SimplifyCFG merges the returns into a select.
    auto* ret = llvm::cast<llvm::ReturnInst>(
      module->getFunction("f")->back().getTerminator());
    auto* select = llvm::dyn_cast<llvm::SelectInst>(ret->getReturnValue());
    ASSERT_NE(nullptr, select) << object;
    EXPECT_EQ(module->getNamedGlobal("desc"), select->getTrueValue()) << object;
    EXPECT_EQ(module->getNamedGlobal("embed_desc"), select->getFalseValue())
      << object;
  }
}

TEST_F(NoAllocIRTest, FoldTagTestsKeepsOtherLoads)
{
  const char* object = "  %o = call ptr @pony_alloc_small(ptr null, i32 0)\n";
  const std::pair<const char*, std::string> cases[] = {
    {"not a new object",
      "  store volatile ptr @desc, ptr %p\n"
      "  %d = load ptr, ptr %p\n"},
    {"the stored global isn't a descriptor",
      std::string(object) +
      "  store volatile ptr @other, ptr %o\n"
      "  %d = load ptr, ptr %o\n"},
    {"a field",
      std::string(object) +
      "  store volatile ptr @desc, ptr %o\n"
      "  %a = getelementptr inbounds i8, ptr %o, i64 8\n"
      "  %d = load ptr, ptr %a\n"},
    {"the store is to a field",
      std::string(object) +
      "  %a = getelementptr inbounds i8, ptr %o, i64 8\n"
      "  store volatile ptr @desc, ptr %a\n"
      "  %d = load ptr, ptr %o\n"},
    {"the stored value isn't a global",
      std::string(object) +
      "  store volatile ptr %p, ptr %o\n"
      "  %d = load ptr, ptr %o\n"},
    {"the store is after the load",
      std::string(object) +
      "  %d = load ptr, ptr %o\n"
      "  store volatile ptr @desc, ptr %o\n"},
    {"the load has another type",
      std::string(object) +
      "  store volatile ptr @desc, ptr %o\n"
      "  %i = load i64, ptr %o\n"
      "  %d = inttoptr i64 %i to ptr\n"},
    {"the offset isn't constant",
      "  %i = ptrtoint ptr %p to i64\n" + std::string(object) +
      "  store volatile ptr @desc, ptr %o\n"
      "  %a = getelementptr inbounds i8, ptr %o, i64 %i\n"
      "  %d = load ptr, ptr %a\n"},
    {"only one path stores the descriptor",
      "  %c = icmp eq ptr %p, null\n" + std::string(object) +
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  store volatile ptr @desc, ptr %o\n"
      "  br label %b\n"
      "b:\n"
      "  %d = load ptr, ptr %o\n"},
    {"the load is volatile",
      std::string(object) +
      "  store volatile ptr @desc, ptr %o\n"
      "  %d = load volatile ptr, ptr %o\n"},
  };

  for(const auto& [name, body] : cases)
  {
    parse((std::string("@desc = external constant ptr, !pony.descriptor !0\n"
      "@other = external constant ptr\n"
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "define ptr @f(ptr %p) {\n") + body +
      "  ret ptr %d\n"
      "}\n"
      "!0 = !{}\n").c_str());
    run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
    EXPECT_EQ(count_loads("f"), 1u) << name;
  }
}

// A module with @f, for the tests of objects that reach a comparison through a
// phi, a select or a freeze. Nothing is known about the arguments %p and %c.
static std::string joined_objects_ir(const std::string& body)
{
  return "target datalayout = \"p:64:64\"\n"
    "@desc = external constant ptr, !pony.descriptor !0\n"
    "@other_desc = external constant ptr, !pony.descriptor !0\n"
    "@number_desc = external constant ptr, !pony.descriptor !0\n"
    // Two types with a field count and two words of bits for traits. Only the
    // second type has bit 2 of the second word.
    "@first_bits = constant [2 x i64] [i64 -1, i64 2]\n"
    "@second_bits = constant [2 x i64] [i64 -1, i64 6]\n"
    "@first_type = constant { i32, ptr } { i32 3, ptr @first_bits }, "
      "!pony.descriptor !0\n"
    "@second_type = constant { i32, ptr } { i32 3, ptr @second_bits }, "
      "!pony.descriptor !0\n"
    "@string = constant ptr @desc\n"
    "@variable = global ptr @desc\n"
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "declare i1 @more(ptr)\n"
    "define i1 @f(ptr %p, i1 %c) {\n"
    "entry:\n" + body +
    "}\n"
    "!0 = !{}\n";
}

TEST_F(NoAllocIRTest, FoldTagTestsOfJoinedObjects)
{
  struct
  {
    const char* name;
    const char* body;
    bool result;
  } cases[] = {
    {"objects of both branches",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %y, %b ]\n"
      "  %r = icmp slt ptr %o, null\n"
      "  ret i1 %r\n",
      false},
    {"embedded object in one branch",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  %ye = getelementptr inbounds i8, ptr %y, i64 16\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %ye, %b ]\n"
      "  %r = icmp slt ptr %o, null\n"
      "  ret i1 %r\n",
      false},
    {"global in one branch",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %b\n"
      "b:\n"
      "  %o = phi ptr [ %x, %a ], [ @string, %entry ]\n"
      "  %r = icmp slt ptr %o, null\n"
      "  ret i1 %r\n",
      false},
    {"select",
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %y\n"
      "  %o = select i1 %c, ptr %x, ptr %y\n"
      "  %r = icmp slt ptr %o, null\n"
      "  ret i1 %r\n",
      false},
    {"freeze",
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  %o = freeze ptr %x\n"
      "  %r = icmp slt ptr %o, null\n"
      "  ret i1 %r\n",
      false},
    {"object of a loop",
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %loop\n"
      "loop:\n"
      "  %o = phi ptr [ %x, %entry ], [ %n, %loop ]\n"
      "  %again = call i1 @more(ptr %o)\n"
      "  %n = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %n\n"
      "  br i1 %again, label %loop, label %done\n"
      "done:\n"
      "  %r = icmp slt ptr %o, null\n"
      "  ret i1 %r\n",
      false},
    {"phi that is its own input",
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %loop\n"
      "loop:\n"
      "  %o = phi ptr [ %x, %entry ], [ %o, %loop ]\n"
      "  %again = call i1 @more(ptr %o)\n"
      "  br i1 %again, label %loop, label %done\n"
      "done:\n"
      "  %r = icmp slt ptr %o, null\n"
      "  ret i1 %r\n",
      false},
    {"same type from both branches",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %y\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %y, %b ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @desc\n"
      "  ret i1 %r\n",
      true},
    {"same type at different offsets",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @other_desc, ptr %y\n"
      "  %ye = getelementptr inbounds i8, ptr %y, i64 16\n"
      "  store volatile ptr @desc, ptr %ye\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %ye, %b ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @desc\n"
      "  ret i1 %r\n",
      true},
    {"embedded object of either object",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @other_desc, ptr %x\n"
      "  %xe = getelementptr inbounds i8, ptr %x, i64 16\n"
      "  store volatile ptr @desc, ptr %xe\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @other_desc, ptr %y\n"
      "  %ye = getelementptr inbounds i8, ptr %y, i64 16\n"
      "  store volatile ptr @desc, ptr %ye\n"
      "  br label %join\n"
      "join:\n"
      "  %outer = phi ptr [ %x, %a ], [ %y, %b ]\n"
      "  %o = getelementptr inbounds i8, ptr %outer, i64 16\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @desc\n"
      "  ret i1 %r\n",
      true},
    {"phi of a phi",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  %c2 = call i1 @more(ptr null)\n"
      "  br i1 %c2, label %again, label %inner\n"
      "again:\n"
      "  %z = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %z\n"
      "  br label %inner\n"
      "inner:\n"
      "  %i = phi ptr [ %x, %a ], [ %z, %again ]\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %y\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %i, %inner ], [ %y, %b ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @desc\n"
      "  ret i1 %r\n",
      true},
    {"trait of neither type",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @first_type, ptr %x\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @second_type, ptr %y\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %y, %b ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %f = getelementptr inbounds i8, ptr %d, i64 8\n"
      "  %t = load ptr, ptr %f\n"
      "  %g = getelementptr inbounds i8, ptr %t, i64 8\n"
      "  %w = load i64, ptr %g\n"
      "  %m = and i64 %w, 8\n"
      "  %r = icmp ne i64 %m, 0\n"
      "  ret i1 %r\n",
      false},
    {"trait of both types",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @first_type, ptr %x\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @second_type, ptr %y\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %y, %b ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %f = getelementptr inbounds i8, ptr %d, i64 8\n"
      "  %t = load ptr, ptr %f\n"
      "  %g = getelementptr inbounds i8, ptr %t, i64 8\n"
      "  %w = load i64, ptr %g\n"
      "  %m = and i64 %w, 2\n"
      "  %r = icmp ne i64 %m, 0\n"
      "  ret i1 %r\n",
      true},
    {"trait that uses the lowest bit",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @first_type, ptr %x\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @second_type, ptr %y\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %y, %b ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %f = getelementptr inbounds i8, ptr %d, i64 8\n"
      "  %t = load ptr, ptr %f\n"
      "  %g = getelementptr inbounds i8, ptr %t, i64 8\n"
      "  %w = load i64, ptr %g\n"
      "  %r = trunc i64 %w to i1\n"
      "  ret i1 %r\n",
      false},
    {"field count of both types",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @first_type, ptr %x\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @second_type, ptr %y\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %y, %b ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %n = load i32, ptr %d\n"
      "  %r = icmp eq i32 %n, 3\n"
      "  ret i1 %r\n",
      true},
    {"number in one branch",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %b\n"
      "b:\n"
      "  %o = phi ptr [ %x, %a ], [ inttoptr (i64 -9223372036854775804 to ptr), %entry ]\n"
      "  %t = icmp slt ptr %o, null\n"
      "  br i1 %t, label %number, label %object\n"
      "number:\n"
      "  ret i1 false\n"
      "object:\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @number_desc\n"
      "  ret i1 %r\n",
      false},
    {"argument on an edge that InstCombine finds dead",
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  %t = icmp slt ptr %x, null\n"
      "  %z = zext i1 %t to i64\n"
      "  %n = icmp eq i64 %z, 0\n"
      "  br i1 %n, label %object, label %join\n"
      "object:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %y\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %y, %object ], [ %p, %entry ]\n"
      "  %more = call i1 @more(ptr %o)\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @desc\n"
      "  ret i1 %r\n",
      true},
    {"phi at two offsets",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  %xe = getelementptr inbounds i8, ptr %x, i64 16\n"
      "  store volatile ptr @other_desc, ptr %xe\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %y\n"
      "  %ye = getelementptr inbounds i8, ptr %y, i64 16\n"
      "  store volatile ptr @other_desc, ptr %ye\n"
      "  br label %join\n"
      "join:\n"
      "  %i = phi ptr [ %x, %a ], [ %y, %b ]\n"
      "  %e = getelementptr inbounds i8, ptr %i, i64 16\n"
      "  %c2 = call i1 @more(ptr %e)\n"
      "  br i1 %c2, label %k, label %l\n"
      "k:\n"
      "  br label %l\n"
      "l:\n"
      "  %o = phi ptr [ %i, %join ], [ %e, %k ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @number_desc\n"
      "  ret i1 %r\n",
      false},
    {"same type of a select",
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %y\n"
      "  %o = select i1 %c, ptr %x, ptr %y\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @desc\n"
      "  ret i1 %r\n",
      true},
    {"same type in a loop",
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %loop\n"
      "loop:\n"
      "  %o = phi ptr [ %x, %entry ], [ %n, %loop ]\n"
      "  %again = call i1 @more(ptr %o)\n"
      "  %n = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %n\n"
      "  br i1 %again, label %loop, label %done\n"
      "done:\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @desc\n"
      "  ret i1 %r\n",
      true},
    {"string and object",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %b\n"
      "b:\n"
      "  %o = phi ptr [ %x, %a ], [ @string, %entry ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @desc\n"
      "  ret i1 %r\n",
      true},
    {"neither type",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @other_desc, ptr %y\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %y, %b ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @number_desc\n"
      "  ret i1 %r\n",
      false},
    {"not equal to either type",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @other_desc, ptr %y\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %y, %b ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp ne ptr %d, @number_desc\n"
      "  ret i1 %r\n",
      true},
    {"one store for the objects of both branches",
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  %o = select i1 %c, ptr %x, ptr %y\n"
      "  store volatile ptr @first_type, ptr %o\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @first_type\n"
      "  ret i1 %r\n",
      true},
    {"one store of an integer for both objects",
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  %o = select i1 %c, ptr %x, ptr %y\n"
      "  store volatile i64 ptrtoint (ptr @first_type to i64), ptr %o\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @first_type\n"
      "  ret i1 %r\n",
      true}
  };

  for(const auto& [name, body, result] : cases)
  {
    parse(joined_objects_ir(body).c_str());
    run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs())) << name;
    auto* ret = llvm::cast<llvm::ReturnInst>(
      module->getFunction("f")->back().getTerminator());
    EXPECT_EQ(llvm::ConstantInt::getBool(module->getContext(), result),
      ret->getReturnValue()) << name;
  }
}

TEST_F(NoAllocIRTest, FoldTagTestsKeepsOtherJoins)
{
  const std::pair<const char*, const char*> cases[] = {
    {"argument in one branch",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  br label %join\n"
      "b:\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %p, %b ]\n"
      "  %r = icmp slt ptr %o, null\n"
      "  ret i1 %r\n"},
    {"loaded pointer in one branch",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  br label %join\n"
      "b:\n"
      "  %l = load ptr, ptr %p\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %l, %b ]\n"
      "  %r = icmp slt ptr %o, null\n"
      "  ret i1 %r\n"},
    {"argument as the true value of a select",
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  %o = select i1 %c, ptr %p, ptr %x\n"
      "  %r = icmp slt ptr %o, null\n"
      "  ret i1 %r\n"},
    {"argument as the false value of a select",
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  %o = select i1 %c, ptr %x, ptr %p\n"
      "  %r = icmp slt ptr %o, null\n"
      "  ret i1 %r\n"},
    {"trait of one of two types",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @first_type, ptr %x\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @second_type, ptr %y\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %y, %b ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %f = getelementptr inbounds i8, ptr %d, i64 8\n"
      "  %t = load ptr, ptr %f\n"
      "  %g = getelementptr inbounds i8, ptr %t, i64 8\n"
      "  %w = load i64, ptr %g\n"
      "  %m = and i64 %w, 4\n"
      "  %r = icmp ne i64 %m, 0\n"
      "  ret i1 %r\n"},
    {"tag of a number in one branch",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %b\n"
      "b:\n"
      "  %o = phi ptr [ %x, %a ], [ inttoptr (i64 -9223372036854775804 to ptr), %entry ]\n"
      "  %r = icmp slt ptr %o, null\n"
      "  ret i1 %r\n"},
    {"comparison with an unknown type",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @other_desc, ptr %y\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %y, %b ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %p, %d\n"
      "  ret i1 %r\n"},
    {"comparison of a type with an unknown one",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @other_desc, ptr %y\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %y, %b ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, %p\n"
      "  ret i1 %r\n"},
    {"floating-point arithmetic on the traits",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @first_type, ptr %x\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @second_type, ptr %y\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %y, %b ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %f = getelementptr inbounds i8, ptr %d, i64 8\n"
      "  %t = load ptr, ptr %f\n"
      "  %g = getelementptr inbounds i8, ptr %t, i64 8\n"
      "  %w = load i64, ptr %g\n"
      "  %h = uitofp i64 %w to double\n"
      "  %i = fptoui double %h to i64\n"
      "  %r = icmp eq i64 %i, 99\n"
      "  ret i1 %r\n"},
    {"trait of an unknown type",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @first_type, ptr %x\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %y\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %y, %b ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %f = getelementptr inbounds i8, ptr %d, i64 8\n"
      "  %t = load ptr, ptr %f\n"
      "  %g = getelementptr inbounds i8, ptr %t, i64 8\n"
      "  %w = load i64, ptr %g\n"
      "  %m = and i64 %w, 8\n"
      "  %r = icmp ne i64 %m, 0\n"
      "  ret i1 %r\n"},
    {"volatile load of the traits",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @first_type, ptr %x\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @second_type, ptr %y\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %y, %b ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %f = getelementptr inbounds i8, ptr %d, i64 8\n"
      "  %t = load ptr, ptr %f\n"
      "  %g = getelementptr inbounds i8, ptr %t, i64 8\n"
      "  %w = load volatile i64, ptr %g\n"
      "  %m = and i64 %w, 8\n"
      "  %r = icmp ne i64 %m, 0\n"
      "  ret i1 %r\n"},
    {"integer that is not a tagged number",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %b\n"
      "b:\n"
      "  %o = phi ptr [ %x, %a ], [ inttoptr (i64 4096 to ptr), %entry ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @number_desc\n"
      "  ret i1 %r\n"},
    {"offset that can leave the object",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  %ye = getelementptr i8, ptr %y, i64 16\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %ye, %b ]\n"
      "  %r = icmp slt ptr %o, null\n"
      "  ret i1 %r\n"},
    {"one of two types",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @other_desc, ptr %y\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %y, %b ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @desc\n"
      "  ret i1 %r\n"},
    {"other of two types",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @other_desc, ptr %y\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %y, %b ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp ne ptr %d, @other_desc\n"
      "  ret i1 %r\n"},
    {"type of an argument in one branch",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %join\n"
      "b:\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %p, %b ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @number_desc\n"
      "  ret i1 %r\n"},
    {"no type in one branch",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %y, %b ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @desc\n"
      "  ret i1 %r\n"},
    {"type of a field in one branch",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %y\n"
      "  %ye = getelementptr inbounds i8, ptr %y, i64 16\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %ye, %b ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @desc\n"
      "  ret i1 %r\n"},
    {"type stored on one path to the phi",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  %c2 = call i1 @more(ptr null)\n"
      "  br i1 %c2, label %typed, label %join\n"
      "typed:\n"
      "  store volatile ptr @desc, ptr %y\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %y, %b ], [ %y, %typed ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @desc\n"
      "  ret i1 %r\n"},
    {"type stored after the phi",
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %b\n"
      "b:\n"
      "  %o = phi ptr [ %x, %a ], [ %y, %entry ]\n"
      "  %early = load ptr, ptr %o\n"
      "  store volatile ptr @desc, ptr %y\n"
      "  %r = icmp eq ptr %early, @desc\n"
      "  ret i1 %r\n"},
    {"type stored only for the object of the last round",
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %loop\n"
      "loop:\n"
      "  %o = phi ptr [ %x, %entry ], [ %n, %next ]\n"
      "  %n = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  %again = call i1 @more(ptr %o)\n"
      "  br i1 %again, label %next, label %done\n"
      "next:\n"
      "  call i1 @more(ptr %n)\n"
      "  br label %loop\n"
      "done:\n"
      "  store volatile ptr @desc, ptr %n\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @desc\n"
      "  ret i1 %r\n"},
    {"atomic load",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %join\n"
      "b:\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %y\n"
      "  br label %join\n"
      "join:\n"
      "  %o = phi ptr [ %x, %a ], [ %y, %b ]\n"
      "  %d = load atomic ptr, ptr %o acquire, align 8\n"
      "  %r = icmp eq ptr %d, @desc\n"
      "  ret i1 %r\n"},
    {"offset that changes in a loop",
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %loop\n"
      "loop:\n"
      "  %o = phi ptr [ %x, %entry ], [ %n, %loop ]\n"
      "  %again = call i1 @more(ptr %o)\n"
      "  %n = getelementptr inbounds i8, ptr %o, i64 8\n"
      "  br i1 %again, label %loop, label %done\n"
      "done:\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @desc\n"
      "  ret i1 %r\n"},
    {"variable global in one branch",
      "  br i1 %c, label %a, label %b\n"
      "a:\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %x\n"
      "  br label %b\n"
      "b:\n"
      "  %o = phi ptr [ %x, %a ], [ @variable, %entry ]\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @desc\n"
      "  ret i1 %r\n"},
    {"one store for both objects after the load",
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  %o = select i1 %c, ptr %x, ptr %y\n"
      "  %d = load ptr, ptr %o\n"
      "  store volatile ptr @first_type, ptr %o\n"
      "  %r = icmp eq ptr %d, @first_type\n"
      "  ret i1 %r\n"},
    {"store in another field of both objects",
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  %o = select i1 %c, ptr %x, ptr %y\n"
      "  %of = getelementptr inbounds i8, ptr %o, i64 8\n"
      "  store volatile ptr @first_type, ptr %of\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @first_type\n"
      "  ret i1 %r\n"},
    {"one store of half a descriptor",
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  %o = select i1 %c, ptr %x, ptr %y\n"
      "  store volatile i32 ptrtoint (ptr @first_type to i32), ptr %o\n"
      "  %d = load ptr, ptr %o\n"
      "  %r = icmp eq ptr %d, @first_type\n"
      "  ret i1 %r\n"}
  };

  for(const auto& [name, body] : cases)
  {
    parse(joined_objects_ir(body).c_str());
    run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
    bool has_comparison = false;

    for(llvm::Instruction& inst : llvm::instructions(module->getFunction("f")))
      has_comparison |= llvm::isa<llvm::ICmpInst>(inst);

    EXPECT_TRUE(has_comparison) << name;
  }
}

TEST_F(NoAllocIRTest, FoldTagTestsLimitsInputs)
{
  // A chain of freezes or selects. Each freeze has one input, each select two.
  const std::tuple<const char*, int, bool> chains[] = {
    {"freeze ptr %j", 256, true},
    {"freeze ptr %j", 257, false},
    {"select i1 %c, ptr %j0, ptr %j", 128, true},
    {"select i1 %c, ptr %j0, ptr %j", 129, false},
  };

  for(const auto& [link, length, folds] : chains)
  {
    for(const char* result : {"  %r = icmp slt ptr %j, null\n",
      "  %d = load ptr, ptr %j\n  %r = icmp eq ptr %d, @desc\n"})
    {
      std::string body =
        "  %j0 = call ptr @pony_alloc_small(ptr null, i32 0)\n"
        "  store volatile ptr @desc, ptr %j0\n";

      for(int i = 1; i <= length; i++)
        body += "  %j" + ((i == length) ? "" : std::to_string(i)) + " = " +
          link + std::to_string(i - 1) + "\n";

      parse(joined_objects_ir(body + result + "  ret i1 %r\n").c_str());
      run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
      auto* ret = llvm::cast<llvm::ReturnInst>(
        module->getFunction("f")->back().getTerminator());
      EXPECT_EQ(folds, llvm::isa<llvm::Constant>(ret->getReturnValue()))
        << length << " " << link << result;
    }
  }
}

TEST_F(NoAllocIRTest, FoldTagTestsLimitsDescriptorSteps)
{
  // The comparison, two loads, two address computations and this many xors.
  for(int xors : {3, 4})
  {
    std::string body =
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @first_type, ptr %x\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @second_type, ptr %y\n"
      "  %o0 = select i1 %c, ptr %x, ptr %y\n";

    // With more than 16 inputs, each test is only folded on its own.
    for(int i = 1; i <= 16; i++)
      body += "  %u" + std::to_string(i) + " = load volatile i1, ptr %p\n"
        "  %o" + std::to_string(i) + " = select i1 %u" + std::to_string(i) +
        ", ptr %x, ptr %o" + std::to_string(i - 1) + "\n";

    body +=
      "  %d = load ptr, ptr %o16\n"
      "  %f = getelementptr inbounds i8, ptr %d, i64 8\n"
      "  %t = load ptr, ptr %f\n"
      "  %g = getelementptr inbounds i8, ptr %t, i64 8\n"
      "  %w0 = load i64, ptr %g\n";

    for(int i = 1; i <= xors; i++)
      body += "  %w" + std::to_string(i) + " = xor i64 %w" +
        std::to_string(i - 1) + ", 1\n";

    body += "  %r = icmp eq i64 %w" + std::to_string(xors) + ", 99\n"
      "  ret i1 %r\n";
    parse(joined_objects_ir(body).c_str());
    run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
    auto* ret = llvm::cast<llvm::ReturnInst>(
      module->getFunction("f")->back().getTerminator());
    EXPECT_EQ(xors == 3, llvm::isa<llvm::Constant>(ret->getReturnValue()))
      << xors;
  }
}

// A join of a new object of @second_type, with one embedded at offset 16, and
// the value %v, followed by `body`. `body` tests the object, and starts in the
// block %test.
static std::string joined_with(const std::string& value,
  const std::string& body)
{
  return joined_objects_ir(
    "  br i1 %c, label %a, label %b\n"
    "a:\n"
    "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  store volatile ptr @second_type, ptr %x\n"
    "  %xe = getelementptr inbounds i8, ptr %x, i64 16\n"
    "  store volatile ptr @second_type, ptr %xe\n"
    "  br label %test\n"
    "b:\n" + value +
    "  br label %test\n"
    "test:\n"
    "  %o = phi ptr [ %x, %a ], [ %v, %b ]\n" + body +
    "keep:\n"
    "  %k = call i1 @more(ptr null)\n"
    "  br label %done\n"
    "done:\n"
    "  ret i1 true\n");
}

static const char* const NEW_FIRST =
  "  %v = call ptr @pony_alloc_small(ptr null, i32 0)\n"
  "  store volatile ptr @first_type, ptr %v\n";

// A number in the low 32 bits that isn't known, and the type 12 above it.
static const char* const NEW_NUMBER =
  "  %pi = ptrtoint ptr %p to i64\n"
  "  %n = and i64 %pi, 4294967295\n"
  "  %t = or i64 %n, -9219994337134247936\n"
  "  %v = inttoptr i64 %t to ptr\n";

// Two numbers that aren't known, of the types 12 and 5.
static const char* const TWO_NUMBERS =
  "  %pi = ptrtoint ptr %p to i64\n"
  "  %n = and i64 %pi, 4294967295\n"
  "  %t1 = or i64 %n, -9219994337134247936\n"
  "  %t2 = or i64 %n, -9221964661971222528\n"
  "  %v1 = inttoptr i64 %t1 to ptr\n"
  "  %v2 = inttoptr i64 %t2 to ptr\n"
  "  %first = load volatile i1, ptr %p, !noundef !0\n"
  "  %v = select i1 %first, ptr %v1, ptr %v2\n";

// Goes to the block %trait if `object` has the trait that only @second_type
// has, and to `otherwise` if not.
static std::string test_trait(const std::string& otherwise,
  const std::string& object = "%o")
{
  return "  %d = load ptr, ptr " + object + "\n"
    "  %f = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %bits = load ptr, ptr %f\n"
    "  %g = getelementptr inbounds i8, ptr %bits, i64 8\n"
    "  %w = load i64, ptr %g\n"
    "  %m = and i64 %w, 4\n"
    "  %z = icmp eq i64 %m, 0\n"
    "  br i1 %z, label %" + otherwise + ", label %trait\n";
}

// Finds the descriptor of an object or a number, like the code that LLVM makes
// of a match, and goes to %keep if it is `type`.
static std::string match_type(const std::string& type)
{
  // Without the stores, LLVM can fold the switch itself.
  return "  %c1 = icmp slt ptr %o, null\n"
    "  br i1 %c1, label %number, label %object\n"
    "number:\n"
    "  %i = ptrtoint ptr %o to i64\n"
    "  %s = lshr i64 %i, 48\n"
    "  %id = and i64 %s, 32767\n"
    "  switch i64 %id, label %never [\n"
    "    i64 12, label %twelve\n"
    "    i64 4, label %four\n"
    "  ]\n"
    "never:\n"
    "  unreachable\n"
    "twelve:\n"
    "  store volatile i8 12, ptr %p\n"
    "  br label %typed\n"
    "four:\n"
    "  store volatile i8 4, ptr %p\n"
    "  br label %typed\n"
    "object:\n"
    "  %od = load ptr, ptr %o\n"
    "  br label %typed\n"
    "typed:\n"
    "  %d = phi ptr [ @number_desc, %twelve ], [ @other_desc, %four ], "
      "[ %od, %object ]\n"
    "  %e = icmp eq ptr %d, @" + type + "\n"
    "  br i1 %e, label %keep, label %done\n";
}

TEST_F(NoAllocIRTest, FoldTagTestsFollowsEachJoinedValue)
{
  const std::string trait_then = "trait:\n"
    "  %d2 = load ptr, ptr %o\n";
  const std::string phi = "  %o = phi ptr [ %x, %a ], [ %v, %b ]\n";
  const std::string joins[] = {
    phi,
    "  %o1 = phi ptr [ %x, %a ], [ %v, %b ]\n  %o = freeze ptr %o1\n",
    "  %o1 = phi ptr [ %x, %a ], [ %v, %b ]\n"
    "  %u = load volatile i1, ptr %p\n"
    "  %o = select i1 %u, ptr %o1, ptr %o1\n"
  };
  const struct
  {
    const char* name;
    std::string ir;
    bool keeps;
  } cases[] = {
    {"type of an object that has the trait",
      joined_with(NEW_FIRST, test_trait("done") + trait_then +
        "  %e = icmp eq ptr %d2, @second_type\n"
        "  br i1 %e, label %done, label %keep\n"), false},
    {"type of an object that doesn't have the trait",
      joined_with(NEW_FIRST, test_trait("other") +
        "trait:\n"
        "  br label %done\n"
        "other:\n"
        "  %d2 = load ptr, ptr %o\n"
        "  %e = icmp eq ptr %d2, @second_type\n"
        "  br i1 %e, label %keep, label %done\n"), false},
    {"case that one of the objects takes",
      joined_with(NEW_FIRST, test_trait("done") + trait_then +
        "  %e = icmp eq ptr %d2, @second_type\n"
        "  br i1 %e, label %keep, label %done\n"), true},
    {"two conditions in one",
      joined_with(NEW_FIRST,
        "  %d = load ptr, ptr %o\n"
        "  %e1 = icmp eq ptr %d, @first_type\n"
        "  %e2 = icmp eq ptr %d, @second_type\n"
        "  %e = and i1 %e1, %e2\n"
        "  br i1 %e, label %keep, label %done\n"), false},
    {"either of two conditions",
      joined_with(NEW_FIRST,
        "  %d = load ptr, ptr %o\n"
        "  %e1 = icmp eq ptr %d, @first_type\n"
        "  %e2 = icmp eq ptr %d, @second_type\n"
        "  %e = or i1 %e1, %e2\n"
        "  br i1 %e, label %done, label %keep\n"), false},
    {"two conditions in a select",
      joined_with(NEW_FIRST,
        "  %d = load ptr, ptr %o\n"
        "  %e1 = icmp eq ptr %d, @first_type\n"
        "  %e2 = icmp eq ptr %d, @second_type\n"
        "  %e = select i1 %e1, i1 %e2, i1 false\n"
        "  br i1 %e, label %keep, label %done\n"), false},
    {"two conditions, and only one is known",
      joined_with(NEW_FIRST,
        "  %d = load ptr, ptr %o\n"
        "  %e1 = load volatile i1, ptr %p\n"
        "  %e2 = icmp eq ptr %d, @number_desc\n"
        "  %e = and i1 %e1, %e2\n"
        "  br i1 %e, label %keep, label %done\n"), false},
    {"one of two conditions isn't known",
      joined_with(NEW_FIRST,
        "  %d = load ptr, ptr %o\n"
        "  %e1 = icmp eq ptr %d, @number_desc\n"
        "  %e2 = load volatile i1, ptr %p\n"
        "  %e = or i1 %e1, %e2\n"
        "  br i1 %e, label %keep, label %done\n"), true},
    {"another type of a number that isn't known",
      joined_with(NEW_NUMBER, match_type("other_desc")), false},
    {"the type of a number that isn't known",
      joined_with(NEW_NUMBER, match_type("number_desc")), true},
    {"the type of the object and not of the number",
      joined_with(NEW_NUMBER, match_type("second_type")), true},
    {"another type of an object that isn't a number",
      joined_with(NEW_NUMBER, match_type("first_type")), false},
    {"another type than that of two numbers",
      joined_with(TWO_NUMBERS, match_type("other_desc")), false},
    {"the type of one of two numbers",
      joined_with(TWO_NUMBERS, match_type("number_desc")), true},
    {"type of an embedded object",
      joined_with(NEW_FIRST + std::string(
        "  %ve = getelementptr inbounds i8, ptr %v, i64 16\n"
        "  store volatile ptr @first_type, ptr %ve\n"),
        "  %oe = getelementptr inbounds i8, ptr %o, i64 16\n" +
        test_trait("other", "%oe") +
        "trait:\n"
        "  br label %done\n"
        "other:\n"
        "  %d2 = load ptr, ptr %oe\n"
        "  %e = icmp eq ptr %d2, @second_type\n"
        "  br i1 %e, label %keep, label %done\n"), false},
    {"comparison with the address of a global",
      joined_with("  %v = getelementptr inbounds i8, ptr @string, i64 0\n",
        "  %d = load ptr, ptr %o\n"
        "  %e1 = icmp eq ptr %d, @second_type\n"
        "  br i1 %e1, label %done, label %global\n"
        "global:\n"
        "  %e = icmp eq ptr %o, @string\n"
        "  br i1 %e, label %done, label %keep\n"), false},
    {"low bits of a number that isn't known",
      joined_with(NEW_NUMBER,
        "  %i = ptrtoint ptr %o to i64\n"
        "  %l = trunc i64 %i to i32\n"
        "  %c1 = icmp slt ptr %o, null\n"
        "  %e1 = icmp eq i32 %l, 7\n"
        "  %e = and i1 %c1, %e1\n"
        "  br i1 %e, label %keep, label %done\n"), true},
    {"argument",
      joined_with("  %v = getelementptr inbounds i8, ptr %p, i64 0\n",
        test_trait("done") + trait_then +
        "  %e = icmp eq ptr %d2, @second_type\n"
        "  br i1 %e, label %done, label %keep\n"), true},
    {"object without a descriptor",
      joined_with("  %v = call ptr @pony_alloc_small(ptr null, i32 0)\n",
        test_trait("done") + trait_then +
        "  %e = icmp eq ptr %d2, @second_type\n"
        "  br i1 %e, label %done, label %keep\n"), true}
  };

  for(const auto& [name, ir, keeps] : cases)
  {
    for(const std::string& join : joins)
    {
      std::string joined = ir;
      joined.replace(joined.find(phi), phi.size(), join);
      parse(joined.c_str());
      run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
      EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs())) << name << join;
      EXPECT_EQ(keeps, has_call("f", "more")) << name << join;
    }
  }
}

TEST_F(NoAllocIRTest, FoldTagTestsKeepsValueOfEarlierIteration)
{
  // %o is %x in the first iteration and %y after that. %old is the result of
  // the type test in the iteration before, so it can differ from the result for
  // %o.
  const char* const loops[] = {
    // Another phi in the block of %o.
    "  %old = phi i1 [ false, %entry ], [ %is, %next ]\n"
    "  %d = load ptr, ptr %o\n"
    "  %is = icmp eq ptr %d, @second_type\n"
    "  %both = and i1 %old, %is\n"
    "  %r = xor i1 %is, %old\n"
    "  br i1 %r, label %keep, label %next\n",
    // %old is used in a block that only runs for %y.
    "  %old = phi i1 [ false, %entry ], [ %is, %next ]\n"
    "  %d = load ptr, ptr %o\n"
    "  %is = icmp eq ptr %d, @second_type\n"
    "  br i1 %is, label %second, label %next\n"
    "second:\n"
    "  br i1 %old, label %next, label %keep\n",
    "  %old = phi i1 [ false, %entry ], [ %is, %next ]\n"
    "  %d = load ptr, ptr %o\n"
    "  %is = icmp eq ptr %d, @second_type\n"
    "  br i1 %is, label %second, label %next\n"
    "second:\n"
    "  br i1 %old, label %keep, label %next\n"
  };

  for(const char* loop : loops)
  {
    parse(joined_objects_ir(std::string(
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @first_type, ptr %x\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @second_type, ptr %y\n"
      "  br label %loop\n"
      "loop:\n"
      "  %o = phi ptr [ %x, %entry ], [ %y, %next ]\n") + loop +
      "next:\n"
      "  %again = load volatile i1, ptr %p\n"
      "  br i1 %again, label %loop, label %done\n"
      "keep:\n"
      "  %k = call i1 @more(ptr null)\n"
      "  br label %done\n"
      "done:\n"
      "  ret i1 true\n").c_str());
    run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs())) << loop;
    EXPECT_TRUE(has_call("f", "more")) << loop;
  }
}

TEST_F(NoAllocIRTest, FoldTagTestsKeepsResultThatIsNotKnown)
{
  // %o is a new object of one of two types. In all but the last case, the
  // result depends on %u, which isn't known.
  const std::string select = "  %o = select i1 %c, ptr %x, ptr %y\n";
  const std::string tested = select + "  %d = load ptr, ptr %o\n"
    "  %t = icmp eq ptr %d, @number_desc\n";
  const std::string branch = "  br i1 %u, label %l, label %r\n";
  const std::string both = branch +
    "l:\n"
    "  br label %m\n"
    "r:\n"
    "  br label %m\n"
    "m:\n"
    "  %n = phi i32 [ 1, %l ], [ 3, %r ]\n";
  const std::string first_or_true = "  %d = load ptr, ptr %o\n"
    "  %t = icmp eq ptr %d, @first_type\n"
    "  %v = select i1 %t, i1 %u, i1 true\n";
  const std::string bit =
    "  %b = and i32 %n, 2\n"
    "  %v = icmp eq i32 %b, 0\n";
  std::string many;

  for(int i = 0; i < 9000; i++)
    many += "  %m" + std::to_string(i) + " = load volatile i1, ptr %p\n";

  const struct
  {
    const char* name;
    std::string body;
  } cases[] = {
    {"block that doesn't only run after the test",
      "  br i1 %u, label %j, label %m\n"
      "j:\n" + tested +
      "  br label %m\n"
      "m:\n"
      "  %v = phi i1 [ %t, %j ], [ true, %entry ]\n"},
    {"values of a phi",
      tested + both + "  %v = icmp eq i32 %n, 1\n"},
    {"bits of the values of a phi", tested + both + bit},
    {"pointers of a phi",
      tested + branch +
      "l:\n"
      "  br label %m\n"
      "r:\n"
      "  br label %m\n"
      "m:\n"
      "  %n = phi ptr [ @first_type, %l ], [ @second_type, %r ]\n"
      "  %v = icmp eq ptr %n, @first_type\n"},
    {"value from before the test, in the same block",
      select + first_or_true},
    {"value from before the test, in an earlier block",
      "  br i1 %c, label %l, label %m\n"
      "l:\n"
      "  br label %m\n"
      "m:\n"
      "  %o = phi ptr [ %x, %l ], [ %y, %entry ]\n" + first_or_true},
    {"values of a select",
      tested + "  %n = select i1 %u, i32 1, i32 3\n" + bit},
    {"result of an invoke",
      tested + branch +
      "l:\n"
      "  %i = invoke i1 @more(ptr %p) to label %m unwind label %lp\n"
      "lp:\n"
      "  %pad = landingpad { ptr, i32 } catch ptr null\n"
      "  br label %m\n"
      "r:\n"
      "  br label %m\n"
      "m:\n"
      "  %v = phi i1 [ %i, %l ], [ true, %r ], [ true, %lp ]\n"},
    {"too many instructions",
      select + "  %d = load ptr, ptr %o\n" + many +
      "  %v = icmp eq ptr %d, @first_type\n"},
  };

  for(const auto& [name, body] : cases)
  {
    std::string ir = joined_objects_ir(
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @first_type, ptr %x\n"
      "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @second_type, ptr %y\n"
      "  %u = load volatile i1, ptr %p\n" + body +
      "  ret i1 %v\n") + "declare i32 @personality(...)\n";
    const std::string signature = "@f(ptr %p, i1 %c)";
    ir.insert(ir.find(signature) + signature.size(),
      " personality ptr @personality");
    parse(ir.c_str());
    run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs())) << name;

    for(const llvm::BasicBlock& block : *module->getFunction("f"))
    {
      if(auto* ret = llvm::dyn_cast<llvm::ReturnInst>(block.getTerminator()))
        EXPECT_FALSE(llvm::isa<llvm::Constant>(ret->getReturnValue())) << name;
    }
  }
}

// @f makes two objects with the same type and stores a new object in the field
// at offset 8 of %x. `before_join` can do the same for %y. @f matches what it
// loads from that field of one of them against a number.
static std::string joined_field_ir(const std::string& before_join,
  const std::string& after_join, const std::string& join)
{
  return joined_objects_ir(
    "  %i1 = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  store volatile ptr @desc, ptr %i1\n"
    "  %i2 = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  store volatile ptr @other_desc, ptr %i2\n"
    "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  store volatile ptr @first_type, ptr %x\n"
    "  %xf = getelementptr inbounds i8, ptr %x, i64 8\n"
    "  store ptr %i1, ptr %xf\n"
    "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  store volatile ptr @first_type, ptr %y\n"
    "  %yf = getelementptr inbounds i8, ptr %y, i64 8\n" + before_join +
    "  br i1 %c, label %a, label %test\n"
    "a:\n"
    "  br label %test\n"
    "test:\n" + join + after_join +
    "  %between = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  %of = getelementptr inbounds i8, ptr %o, i64 8\n"
    "  %l = load ptr, ptr %of\n"
    "  %e = icmp slt ptr %l, null\n"
    "  br i1 %e, label %keep, label %done\n"
    "keep:\n"
    "  %k = call i1 @more(ptr null)\n"
    "  br label %done\n"
    "done:\n"
    "  ret i1 true\n") +
    "declare void @reads(ptr captures(none) readonly)\n"
    "declare void @writes(ptr captures(none))\n"
    "declare void @captures(ptr readonly)\n";
}

TEST_F(NoAllocIRTest, FoldTagTestsForwardsFieldOfJoinedObjects)
{
  const std::string store = "  store ptr %i2, ptr %yf\n";
  const std::string phi = "  %o = phi ptr [ %x, %a ], [ %y, %entry ]\n";
  const struct
  {
    const char* name;
    std::string before;
    std::string after;
    std::string join;
    bool keeps;
  } cases[] = {
    {"phi", store, "", phi, false},
    {"select", store, "", "  %o = select i1 %c, ptr %x, ptr %y\n", false},
    {"freeze of a select", store, "",
      "  %o1 = select i1 %c, ptr %x, ptr %y\n  %o = freeze ptr %o1\n", false},
    {"select of a phi and an object", store, "",
      "  %o1 = phi ptr [ %x, %a ], [ %y, %entry ]\n"
      "  %u = load volatile i1, ptr %p\n"
      "  %o = select i1 %u, ptr %o1, ptr %x\n", false},
    {"call that only reads", store, "  call void @reads(ptr %o)\n", phi, false},
    {"store in another field", store,
      "  %og = getelementptr inbounds i8, ptr %o, i64 16\n"
      "  store ptr %p, ptr %og\n", phi, false},
    {"pointer stored as an integer",
      "  %ii = ptrtoint ptr %i2 to i64\n  store i64 %ii, ptr %yf\n", "", phi,
      false},
    {"half a pointer stored as an integer",
      "  %ii = ptrtoint ptr %i2 to i32\n  store i32 %ii, ptr %yf\n", "", phi,
      true},
    {"another integer", "  store i64 8, ptr %yf\n", "", phi, true},
    {"no store", "", "", phi, true},
    {"store of something that isn't known", "  store ptr %p, ptr %yf\n", "",
      phi, true},
    {"two stores", store + "  store ptr %p, ptr %yf\n", "", phi, true},
    {"store after the join", "", "  store ptr %i2, ptr %yf\n", phi, true},
    {"second store after the join", store, "  store ptr %p, ptr %yf\n", phi,
      true},
    {"store through the join", store,
      "  %og = getelementptr inbounds i8, ptr %o, i64 8\n"
      "  store ptr %p, ptr %og\n", phi, true},
    {"store of part of the field", store,
      "  %og = getelementptr inbounds i8, ptr %y, i64 12\n"
      "  store i32 -1, ptr %og\n", phi, true},
    {"store at an offset that isn't known", store,
      "  %q = ptrtoint ptr %p to i64\n"
      "  %og = getelementptr inbounds i8, ptr %y, i64 %q\n"
      "  store ptr %p, ptr %og\n", phi, true},
    {"call that can write", store, "  call void @writes(ptr %o)\n", phi, true},
    {"call that can keep the object", store, "  call void @captures(ptr %y)\n",
      phi, true},
    {"object that is stored", store, "  store ptr %y, ptr %p\n", phi, true},
    {"store on one of two paths",
      "  %u = load volatile i1, ptr %p\n"
      "  br i1 %u, label %s, label %t\n"
      "s:\n" + store +
      "  br label %t\n"
      "t:\n", "", "  %o = phi ptr [ %x, %a ], [ %y, %t ]\n", true},
    {"wider store that starts before the field", store +
      "  %pi = ptrtoint ptr %p to i128\n"
      "  store i128 %pi, ptr %y\n", "", phi, true},
    {"store through an earlier select",
      "  %z = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  %u = load volatile i1, ptr %p\n"
      "  %q = select i1 %u, ptr %y, ptr %z\n"
      "  %qf = getelementptr inbounds i8, ptr %q, i64 8\n"
      "  store ptr %i2, ptr %qf\n", "", phi, true},
    {"argument", store, "",
      "  %o = phi ptr [ %x, %a ], [ %p, %entry ]\n", true}
  };

  for(const auto& [name, before, after, join, keeps] : cases)
  {
    parse(joined_field_ir(before, after, join).c_str());
    run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs())) << name;
    EXPECT_EQ(keeps, has_call("f", "more")) << name;
  }
}

TEST_F(NoAllocIRTest, FoldTagTestsForwardsStoreThroughJoin)
{
  // One store sets the field of %x or %y, whichever %o is.
  const std::string stack =
    "  %x = alloca [3 x ptr], align 8\n"
    "  %y = alloca [3 x ptr], align 8\n";
  const std::string heap =
    "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  %y = alloca [3 x ptr], align 8\n";
  const std::string join =
    "  %o = select i1 %c, ptr %x, ptr %y\n"
    "  %of = getelementptr inbounds i8, ptr %o, i64 8\n";
  const std::string store = "  store ptr %i, ptr %of\n";
  const std::string other =
    "  %xf = getelementptr inbounds i8, ptr %x, i64 8\n"
    "  store ptr %p, ptr %xf\n";
  const struct
  {
    const char* name;
    std::string objects;
    std::string before;
    bool keeps_load;
    bool keeps_store;
  } cases[] = {
    {"stack", stack, join + store, false, false},
    {"integer", stack, join +
      "  %ii = ptrtoint ptr %i to i64\n  store i64 %ii, ptr %of\n", false,
      false},
    // The garbage collector can read the field.
    {"heap", heap, join + store, false, true},
    {"volatile store", stack, join + "  store volatile ptr %i, ptr %of\n",
      false, true},
    {"other load", stack, join + store +
      "  %m = load i32, ptr %of\n  store volatile i32 %m, ptr %p\n", false,
      true},
    {"call that reads", stack, join + store + "  call void @reads(ptr %x)\n",
      false, true},
    {"other store before it", stack, join + other + store, true, true},
    {"other store after it", stack, join + store + other, true, true},
    {"another join", stack, join +
      "  %u = load volatile i1, ptr %p\n"
      "  %q = select i1 %u, ptr %x, ptr %y\n"
      "  %qf = getelementptr inbounds i8, ptr %q, i64 8\n"
      "  store ptr %i, ptr %qf\n", true, true},
    {"another field", stack, join +
      "  %og = getelementptr inbounds i8, ptr %o, i64 16\n"
      "  store ptr %i, ptr %og\n", true, true},
    {"store on one of two paths", stack, join +
      "  %u = load volatile i1, ptr %p\n"
      "  br i1 %u, label %s, label %t\n"
      "s:\n" + store + "  br label %t\n"
      "t:\n", true, true},
  };

  for(const auto& [name, objects, before, keeps_load, keeps_store] : cases)
  {
    parse((joined_objects_ir(
      "  %i = call ptr @pony_alloc_small(ptr null, i32 0)\n" + objects +
      before +
      "  %l = load ptr, ptr %of\n"
      "  store volatile ptr %l, ptr %p\n"
      "  ret i1 true\n") +
      "declare void @reads(ptr captures(none) readonly)\n").c_str());
    run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs())) << name;

    bool has_load = false;
    bool has_store = false;

    for(const llvm::Instruction& inst :
      llvm::instructions(*module->getFunction("f")))
    {
      has_load |= (inst.getName() == "l");

      if(auto stored = llvm::dyn_cast<llvm::StoreInst>(&inst))
        has_store |= llvm::isa<llvm::SelectInst>(
          stored->getPointerOperand()->stripPointerCasts()) ||
          llvm::isa<llvm::GetElementPtrInst>(stored->getPointerOperand());
    }

    EXPECT_EQ(keeps_load, has_load) << name;
    EXPECT_EQ(keeps_store, has_store) << name;
  }
}

TEST_F(NoAllocIRTest, FoldTagTestsForwardsFieldOfSameIteration)
{
  // %o is %x, or what %y was in the iteration before. In "one object in a
  // select", it can be the current %y. The field of %y gets a new value in each
  // iteration.
  const std::string make_y =
    "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  store volatile ptr @first_type, ptr %y\n"
    "  %yf = getelementptr inbounds i8, ptr %y, i64 8\n";
  const std::string make_stack_y =
    "  %y = alloca [2 x ptr], align 8\n"
    "  %yf = getelementptr inbounds i8, ptr %y, i64 8\n";
  const std::string make_i2 =
    "  %i2 = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  store volatile ptr @desc, ptr %i2\n";
  const std::string store = make_i2 + "  store ptr %i2, ptr %yf\n";
  const std::string phi =
    "  %o = phi ptr [ %x, %entry ], [ %y, %next ]\n";
  const struct
  {
    const char* name;
    std::string entry;
    std::string loop;
    std::string next;
    bool keeps;
  } cases[] = {
    {"new object in each iteration", "", phi + make_y + store, "", false},
    {"new object before the next iteration", "", phi, make_y + store, false},
    {"one object", make_y, phi + store, "", true},
    {"one object on the stack", make_stack_y, phi + store, "", true},
    {"one object, and a store before the next iteration", make_y, phi, store,
      true},
    {"one object that goes through two joins", make_y,
      "  %o1 = phi ptr [ %x, %entry ], [ %y, %next ]\n"
      "  %u = load volatile i1, ptr %p\n"
      "  %o = select i1 %u, ptr %o1, ptr %x\n" + store, "", true},
    {"one object in a select", make_y,
      "  %first = phi i1 [ true, %entry ], [ false, %next ]\n" + make_i2 +
      "  store ptr %i2, ptr %yf\n"
      "  %o = select i1 %first, ptr %x, ptr %y\n", "", true},
    {"new object in an outer loop", "",
      phi + make_y + "  br label %inner\n"
      "inner:\n"
      "  %oi = phi ptr [ %o, %loop ], [ %y, %inner ]\n" + store +
      "  %oif = getelementptr inbounds i8, ptr %oi, i64 8\n"
      "  %li = load ptr, ptr %oif\n"
      "  store volatile ptr %li, ptr %p\n"
      "  %more = load volatile i1, ptr %p\n"
      "  br i1 %more, label %inner, label %after\n"
      "after:\n", "", true},
  };

  for(const auto& [name, entry, loop, next, keeps] : cases)
  {
    parse((joined_objects_ir(
      "  %i1 = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %i1\n"
      "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @first_type, ptr %x\n"
      "  %xf = getelementptr inbounds i8, ptr %x, i64 8\n"
      "  store ptr %i1, ptr %xf\n" + entry +
      "  br label %loop\n"
      "loop:\n" + loop +
      "  call void @other()\n"
      "  %of = getelementptr inbounds i8, ptr %o, i64 8\n"
      "  %l = load ptr, ptr %of\n"
      "  store volatile ptr %l, ptr %p\n"
      "  br label %next\n"
      "next:\n" + next +
      "  %again = load volatile i1, ptr %p\n"
      "  br i1 %again, label %loop, label %done\n"
      "done:\n"
      "  ret i1 true\n") + "declare void @other()\n").c_str());
    run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs())) << name;

    // The load in the inner loop is the one that the last case is about.
    const char* load = (loop.find("%li") != std::string::npos) ? "li" : "l";
    const llvm::ValueSymbolTable* names =
      module->getFunction("f")->getValueSymbolTable();
    EXPECT_EQ(keeps, names->lookup(load) != nullptr) << name;
  }
}

TEST_F(NoAllocIRTest, FoldTagTestsLimitsJoinedValues)
{
  // A switch that gives %o one of this many objects.
  for(int count : {16, 17})
  {
    std::string blocks;
    std::string targets;
    std::string inputs;

    for(int i = 0; i < count; i++)
    {
      const std::string n = std::to_string(i);
      blocks += "b" + n + ":\n"
        "  %x" + n + " = call ptr @pony_alloc_small(ptr null, i32 0)\n"
        "  store volatile ptr @" + ((i == 0) ? "second_type" : "first_type") +
        ", ptr %x" + n + "\n  br label %test\n";
      inputs += ((i == 0) ? "" : ", ") + ("[ %x" + n) + ", %b" + n + " ]";

      if(i > 0)
        targets += "    i64 " + n + ", label %b" + n + "\n";
    }

    parse(joined_objects_ir(
      "  %i = ptrtoint ptr %p to i64\n"
      "  switch i64 %i, label %b0 [\n" + targets + "  ]\n" + blocks +
      "test:\n"
      "  %o = phi ptr " + inputs + "\n" + test_trait("done") +
      "trait:\n"
      "  %d2 = load ptr, ptr %o\n"
      "  %e = icmp eq ptr %d2, @second_type\n"
      "  br i1 %e, label %done, label %keep\n"
      "keep:\n"
      "  %k = call i1 @more(ptr null)\n"
      "  br label %done\n"
      "done:\n"
      "  ret i1 true\n").c_str());
    run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs())) << count;
    EXPECT_EQ(count > 16, has_call("f", "more")) << count;
  }
}

TEST_F(NoAllocIRTest, FoldTagTestsLimitsEvaluatedInstructions)
{
  // The code behind %o has this many loads for each of the two objects.
  for(int loads : {8000, 8300})
  {
    std::string body;

    for(int i = 0; i < loads; i++)
      body += "  %m" + std::to_string(i) + " = load volatile i1, ptr %p\n";

    parse(joined_with(NEW_FIRST, body + test_trait("done") +
      "trait:\n"
      "  %d2 = load ptr, ptr %o\n"
      "  %e = icmp eq ptr %d2, @second_type\n"
      "  br i1 %e, label %done, label %keep\n").c_str());
    run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
    EXPECT_EQ(loads > 8000, has_call("f", "more")) << loads;
  }
}

TEST_F(NoAllocIRTest, FoldTagTestsLimitsObjectUses)
{
  // Each of these calls is a use of an object whose field is loaded.
  for(int calls : {900, 1100})
  {
    std::string uses;

    for(int i = 0; i < calls; i++)
      uses += "  call void @reads(ptr %y)\n";

    parse(joined_field_ir("  store ptr %i2, ptr %yf\n" + uses, "",
      "  %o = phi ptr [ %x, %a ], [ %y, %entry ]\n").c_str());
    run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
    EXPECT_EQ(calls > 1000, has_call("f", "more")) << calls;
  }
}

// Whether the value with this name can get to a conversion to an integer,
// through any joins in between.
static bool is_converted(const llvm::Function& f, const char* name)
{
  const llvm::Value* value = f.getValueSymbolTable()->lookup(name);

  if(value == nullptr)
    return false;

  llvm::SmallPtrSet<const llvm::Value*, 8> seen{value};
  llvm::SmallVector<const llvm::Value*, 8> work{value};

  while(!work.empty())
  {
    for(const llvm::User* user : work.pop_back_val()->users())
    {
      if(llvm::isa<llvm::PtrToIntInst>(user))
        return true;

      if(llvm::isa<llvm::PHINode, llvm::SelectInst, llvm::FreezeInst>(user) &&
        seen.insert(user).second)
        work.push_back(user);
    }
  }

  return false;
}

// Whether the function stores an integer that isn't a constant. That is the
// number that it read.
static bool stores_integer(const llvm::Function& f)
{
  for(const llvm::Instruction& inst : llvm::instructions(f))
  {
    auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst);

    if((store != nullptr) && store->getValueOperand()->getType()->isIntegerTy(64)
      && !llvm::isa<llvm::Constant>(store->getValueOperand()))
      return true;
  }

  return false;
}

TEST_F(NoAllocIRTest, FoldTagTestsFollowsTypesOfSeveralNumbers)
{
  // The type of the number is 12 or 5, so one of the two tests is true.
  parse(joined_objects_ir(
    "  %pi = ptrtoint ptr %p to i64\n"
    "  %n = and i64 %pi, 4294967295\n"
    "  %t1 = or i64 %n, -9219994337134247936\n"
    "  %t2 = or i64 %n, -9221964661971222528\n"
    "  %v1 = inttoptr i64 %t1 to ptr\n"
    "  %v2 = inttoptr i64 %t2 to ptr\n"
    "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  store volatile ptr @first_type, ptr %x\n"
    "  br i1 %c, label %test, label %a\n"
    "a:\n"
    "  %u = load volatile i1, ptr %p\n"
    "  br i1 %u, label %test, label %b\n"
    "b:\n"
    "  br label %test\n"
    "test:\n"
    "  %o = phi ptr [ %x, %entry ], [ %v1, %a ], [ %v2, %b ]\n"
    "  %c1 = icmp slt ptr %o, null\n"
    "  br i1 %c1, label %number, label %done\n"
    "number:\n"
    "  %i = ptrtoint ptr %o to i64\n"
    "  store volatile i64 %i, ptr %p\n"
    "  %s = lshr i64 %i, 48\n"
    "  %id = and i64 %s, 32767\n"
    "  %q1 = icmp eq i64 %id, 12\n"
    "  br i1 %q1, label %done, label %next\n"
    "next:\n"
    "  %q2 = icmp eq i64 %id, 5\n"
    "  br i1 %q2, label %done, label %keep\n"
    "keep:\n"
    "  %k = call i1 @more(ptr null)\n"
    "  br label %done\n"
    "done:\n"
    "  ret i1 true\n").c_str());
  run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
  EXPECT_FALSE(has_call("f", "more"));
}

TEST_F(NoAllocIRTest, FoldTagTestsReadsNumbersWithoutObjects)
{
  // A read of the number in %o is a use of the address of %x too. HeapToStack
  // only ignores that if a tag test guards the read.
  const std::string number =
    "  %pi = ptrtoint ptr %p to i64\n"
    "  %t = or i64 %pi, -9223372036854775808\n"
    "  %v = inttoptr i64 %t to ptr\n";
  const std::string x =
    "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  store volatile ptr @first_type, ptr %x\n";
  const std::string y =
    "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  store volatile ptr @second_type, ptr %y\n";
  const std::string u = "  %u = load volatile i1, ptr %p\n";
  const std::string xv = "  %o = select i1 %c, ptr %x, ptr %v\n";
  const std::string tag = "  %c1 = icmp slt ptr %o, null\n";
  const std::string go = "  br i1 %c1, label %number, label %done\n";
  const std::string first = "  %d = load ptr, ptr %o\n"
    "  %c1 = icmp eq ptr %d, @first_type\n" + go;
  const struct
  {
    const char* name;
    std::string body;
    bool reads_x;
    bool reads_y;
  } cases[] = {
    {"behind a tag test", xv + tag + go, false, false},
    {"behind a tag test and another condition",
      xv + tag + u +
      "  %both = and i1 %c1, %u\n"
      "  br i1 %both, label %number, label %done\n", false, false},
    {"not behind the opposite of a tag test or another condition",
      xv + tag + u +
      "  %c2 = xor i1 %c1, true\n"
      "  %either = or i1 %c2, %u\n"
      "  br i1 %either, label %done, label %number\n", false, false},
    {"behind a condition that isn't known",
      xv + tag + u +
      "  store volatile i1 %c1, ptr %p\n"
      "  br i1 %u, label %number, label %done\n", true, false},
    {"two objects",
      u + "  %o1 = select i1 %c, ptr %x, ptr %y\n"
      "  %o = select i1 %u, ptr %o1, ptr %v\n" + tag + go, false, false},
    {"object and number, and then an object",
      u + "  %o1 = select i1 %c, ptr %v, ptr %x\n"
      "  %o = select i1 %u, ptr %o1, ptr %y\n" + tag + go, false, false},
    {"global and number",
      u + "  %o1 = select i1 %c, ptr %v, ptr @string\n"
      "  %o = select i1 %u, ptr %o1, ptr %x\n" + tag + go, false, false},
    {"only the first of two objects gets to the read",
      u + "  %o1 = select i1 %c, ptr %x, ptr %y\n"
      "  %o = select i1 %u, ptr %o1, ptr %v\n" + first, true, true},
    {"only the last of two objects gets to the read",
      u + "  %o1 = select i1 %c, ptr %y, ptr %x\n"
      "  %o = select i1 %u, ptr %o1, ptr %v\n" + first, true, true},
    {"in a loop",
      "  br label %loop\n"
      "loop:\n"
      "  %o = phi ptr [ %x, %entry ], [ %v, %next ]\n" + tag +
      "  br i1 %c1, label %read, label %next\n"
      "read:\n"
      "  %i1 = ptrtoint ptr %o to i64\n"
      "  store volatile i64 %i1, ptr %p\n"
      "  br label %next\n"
      "next:\n"
      "  %again = load volatile i1, ptr %p\n"
      "  br i1 %again, label %loop, label %done\n", false, false},
    // Both numbers in %o make the tag test of %k true, but %k is still one of
    // the values that %x can be in.
    {"behind a tag test of a join that has the first join as an input",
      "  br i1 %c, label %test, label %a\n"
      "a:\n" + u +
      "  br i1 %u, label %test, label %b\n"
      "b:\n"
      "  br label %test\n"
      "test:\n"
      "  %o = phi ptr [ %x, %entry ], [ inttoptr (i64 -5 to ptr), %a ],"
        " [ inttoptr (i64 -9 to ptr), %b ]\n"
      "  call void @other()\n" + tag +
      "  br i1 %c1, label %next, label %done\n"
      "next:\n"
      "  %oi = ptrtoint ptr %o to i64\n"
      "  %q = icmp eq i64 %oi, -5\n"
      "  br i1 %q, label %last, label %more\n"
      "more:\n"
      "  call void @other()\n"
      "  br label %last\n"
      "last:\n"
      "  %k = phi ptr [ %o, %next ], [ inttoptr (i64 -7 to ptr), %more ]\n"
      "  call void @other()\n"
      "  %kt = icmp slt ptr %k, null\n"
      "  br i1 %kt, label %kread, label %done\n"
      "kread:\n"
      "  %ki = ptrtoint ptr %k to i64\n"
      "  store volatile i64 %ki, ptr %p\n"
      "  br label %done\n", false, false},
  };

  for(const auto& [name, body, reads_x, reads_y] : cases)
  {
    parse((joined_objects_ir(x + y + number + body +
      "number:\n"
      "  %i = ptrtoint ptr %o to i64\n"
      "  store volatile i64 %i, ptr %p\n"
      "  br label %done\n"
      "done:\n"
      "  ret i1 true\n") + "declare void @other()\n").c_str());
    run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs())) << name;
    const llvm::Function& f = *module->getFunction("f");
    EXPECT_EQ(reads_x, is_converted(f, "x")) << name;
    EXPECT_EQ(reads_y, is_converted(f, "y")) << name;
    EXPECT_TRUE(stores_integer(f)) << name;
  }
}

TEST_F(NoAllocIRTest, FoldTagTestsForwardsFieldOfSelectedObject)
{
  // Each object keeps its own value.
  parse((joined_objects_ir(
    "  %i1 = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  %i2 = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  %x = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  %xf = getelementptr inbounds i8, ptr %x, i64 8\n"
    "  store ptr %i1, ptr %xf\n"
    "  %y = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  %yf = getelementptr inbounds i8, ptr %y, i64 8\n"
    "  store ptr %i2, ptr %yf\n"
    "  %o = select i1 %c, ptr %x, ptr %y\n"
    "  call void @other()\n"
    "  %of = getelementptr inbounds i8, ptr %o, i64 8\n"
    "  %l = load ptr, ptr %of\n"
    "  store volatile ptr %l, ptr %p\n"
    "  ret i1 true\n") + "declare void @other()\n").c_str());
  run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
  const llvm::Function& f = *module->getFunction("f");
  const llvm::ValueSymbolTable* names = f.getValueSymbolTable();
  const llvm::SelectInst* forwarded = nullptr;

  for(const llvm::Instruction& inst : llvm::instructions(f))
  {
    auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst);

    if((store != nullptr) && (store->getPointerOperand() == f.getArg(0)))
      forwarded = llvm::dyn_cast<llvm::SelectInst>(store->getValueOperand());
  }

  ASSERT_NE(nullptr, forwarded);
  EXPECT_EQ(f.getArg(1), forwarded->getCondition());
  EXPECT_EQ(names->lookup("i1"), forwarded->getTrueValue());
  EXPECT_EQ(names->lookup("i2"), forwarded->getFalseValue());
}

// A call of a method of an object from either branch. Both have the same type.
static std::string call_joined_object(const std::string& attrs,
  const std::string& call_attrs)
{
  return std::string(KNOWN_RECEIVER_IR) +
    "@new_desc = available_externally constant %Desc "
      "{ ptr null, ptr @one_target }, !pony.descriptor !99\n"
    "define internal void @caller(i1 %p) " + attrs + " {\n"
    "entry:\n"
    "  %b = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  store volatile ptr @new_desc, ptr %b\n"
    "  br i1 %p, label %a, label %join\n"
    "a:\n"
    "  %b2 = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  store volatile ptr @new_desc, ptr %b2\n"
    "  br label %join\n"
    "join:\n"
    "  %o = phi ptr [ %b2, %a ], [ %b, %entry ]\n" +
    call_method("o", call_attrs) +
    "  ret void\n"
    "}\n"
    "!99 = !{}\n";
}

TEST_F(NoAllocIRTest, FoldTagTestsFindsTargetOfJoinedObjects)
{
  parse(call_joined_object("", "").c_str());
  run(llvm::createModuleToFunctionPassAdaptor(pony::FoldTagTests()));
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(has_call("caller", "one_target"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsTargetOfJoinedObjects)
{
  parse(call_joined_object("#1", "\"pony.noalloc\"").c_str());
  run_second_stage();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(has_call("caller", "one_target"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsPointerComparisons)
{
  // The address of a global or a new object has a clear sign bit, and the
  // address of a global isn't null. Nothing else is known about them.
  const std::pair<const char*, const char*> cases[] = {
    {"slt ptr @one_inst, null", "one_target"},
    {"slt ptr %b, null", "one_target"},
    {"slt ptr %a, null", "one_target"},
    {"slt ptr %l, null", nullptr},
    {"slt ptr %either, null", "one_target"},
    {"slt ptr %unknown, null", nullptr},
    {"slt ptr %numbered, null", nullptr},
    {"eq ptr @one_inst, null", "one_target"},
    {"ne ptr @one_inst, null", "two_target"},
    {"ult ptr @one_inst, inttoptr (i64 4096 to ptr)", nullptr},
    {"slt ptr @one_inst, inttoptr (i64 4096 to ptr)", nullptr},
    {"slt ptr @one_inst, inttoptr (i64 -4096 to ptr)", nullptr},
  };

  for(const auto& [comparison, target] : cases)
  {
    // The call can keep %b on the heap, so the pass makes it direct in place. A
    // wrong result would call the wrong method.
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "@other = external global ptr\n"
      "define internal void @caller() #1 {\n"
      "  %a = alloca ptr, align 8\n"
      "  %l = load ptr, ptr @other, align 8\n"
      "  %b = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  %p = load i1, ptr @other, align 1\n"
      "  %either = select i1 %p, ptr %a, ptr %b\n"
      "  %unknown = select i1 %p, ptr %a, ptr %l\n"
      "  %numbered = select i1 %p, ptr %a, "
        "ptr inttoptr (i64 -9223372036854775804 to ptr)\n"
      "  %c = icmp " + comparison + "\n"
      "  %r = select i1 %c, ptr @two_inst, ptr @one_inst\n" +
      call_method("r", "\"pony.noalloc\"") +
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_second_stage();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs())) << comparison;

    for(const char* other : {"one_target", "two_target"})
      EXPECT_EQ((target != nullptr) && (std::string(other) == target),
        has_call("caller", other)) << comparison << " " << other;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsConstantFromInlinedCall)
{
  // Inlining first turns an argument of start into a constant, which resolves
  // the call in start. With the receiver itself, start needs only the rules of
  // the first stage then.
  const std::tuple<const char*, const char*, const char*> starts[] = {
    {"i1", "false", "  %t = select i1 %c, ptr @two_inst, ptr @one_inst\n"},
    {"ptr", "@one_inst", "  %t = getelementptr i8, ptr %c, i64 0\n"},
  };

  for(const auto& [type_name, value, receiver] : starts)
  {
    const std::string type = type_name;
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "define " + type + " @first(ptr %p, ptr %b) #3 {\n"
      "  %tagged = icmp slt ptr %p, null\n"
      "  %t = select i1 %tagged, ptr @two_inst, ptr @one_inst\n" +
      call_method("t", "\"pony.noalloc\"") +
      "  ret " + type + " " + value + "\n"
      "}\n"
      "define void @start(ptr %b, " + type + " %c) #0 {\n" +
      receiver +
      call_method("t", "\"pony.recorded_call\"=\"m\"") +
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %b) #1 {\n"
      "  %new = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  %c = call " + type + " @first(ptr @one_inst, ptr %new)\n"
      "  call void @start(ptr %b, " + type + " %c) #2\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_inline_held();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_FALSE(has_call("caller", "first"));
    EXPECT_FALSE(has_call("caller", "start")) << type;
    EXPECT_TRUE(has_call("caller", "one_target"));
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsTagBitNeeds64BitPointers)
{
  // An address can have its sign bit set on a 32-bit target.
  const char* tag_test = "icmp slt ptr %t, null";
  const std::tuple<const char*, const char*, const char*, bool> cases[] = {
    {"e-p:64:64", "8", tag_test, true},
    {"e-p:32:32", "4", tag_test, false},
    {"e-p:32:32", "4", "icmp eq ptr %t, null", true},
  };

  for(const auto& [layout, slot_offset, comparison, resolved] : cases)
  {
    std::string ir = std::string("target datalayout = \"") + layout + "\"\n" +
      KNOWN_RECEIVER_IR +
      "define void @start(ptr %t, ptr %b) #0 {\n"
      "  %tagged = " + comparison + "\n"
      "  br i1 %tagged, label %merge, label %object\n"
      "object:\n"
      "  %od = load ptr, ptr %t, align 4\n"
      "  br label %merge\n"
      "merge:\n"
      "  %d = phi ptr [ @two_desc, %0 ], [ %od, %object ]\n"
      "  %slot = getelementptr inbounds i8, ptr %d, i64 " + slot_offset + "\n"
      "  %fn = load ptr, ptr %slot, align 4\n"
      "  call void %fn(ptr %t, ptr %b) \"pony.recorded_call\"=\"m\"\n"
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %b) #1 {\n"
      "  call void @start(ptr @one_inst, ptr %b) #2\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_inline_held();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs())) << layout;
    EXPECT_EQ(!resolved, has_call("caller", "start"))
      << layout << comparison;
    EXPECT_EQ(resolved, has_call("caller", "one_target"))
      << layout << comparison;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsConstantThroughStaleCall)
{
  // The call in the start function runs step_target, which isn't \noalloc\, so
  // the marker on the call is stale. The pass strips the marker and inlines the
  // call. The first stage doesn't count on that, because it could then release
  // more calls and make a function too large for LLVM to inline.
  std::string ir =
    "%Desc = type { ptr, ptr }\n"
    "%Obj = type { ptr }\n"
    "@leaf_desc = available_externally constant %Desc "
      "{ ptr null, ptr @leaf_target }\n"
    "@leaf_inst = available_externally constant %Obj { ptr @leaf_desc }\n"
    "@step_desc = available_externally constant %Desc "
      "{ ptr null, ptr @step_target }\n"
    "@step_inst = available_externally constant %Obj { ptr @step_desc }\n"
    "@keep = constant [1 x ptr] [ptr @caller]\n"
    "define available_externally void @leaf_target(ptr %l, ptr %b) #3 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @step_target(ptr %s, ptr %l, ptr %b) "
      "#4 {\n"
    "  %d = load ptr, ptr %l, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %l, ptr %b) \"pony.recorded_call\"=\"leaf\"\n"
    "  ret void\n"
    "}\n"
    "define void @start(ptr %s, ptr %l, ptr %b) #0 {\n"
    "  %d = load ptr, ptr %s, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %s, ptr %l, ptr %b) #5\n"
    "  ret void\n"
    "}\n"
    "define internal void @caller(ptr %b) #1 {\n"
    "  call void @start(ptr @step_inst, ptr @leaf_inst, ptr %b) #2\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #2 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n"
    "attributes #3 = { \"pony.generated\" }\n"
    "attributes #4 = { \"pony.virtual_target\"=\"vt\" \"pony.generated\" }\n"
    "attributes #5 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" \"pony.can_run_noalloc\" "
      "\"pony.recorded_call\"=\"step\" }\n";

  for(bool user_noinline : {false, true})
  {
    parse(ir.c_str());

    if(!user_noinline)
      module->getFunction("caller")->removeFnAttr(llvm::Attribute::NoInline);

    run_inline_held();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_EQ(!user_noinline, has_call("caller", "start"));
    EXPECT_FALSE(has_call("caller", "step_target"));
    EXPECT_EQ(user_noinline, has_call("caller", "leaf_target"));
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsConstantInlineExclusions)
{
  // In each case the constant would make the inner function's call direct.
  const std::tuple<const char*, const char*, bool> cases[] = {
    {"#3", "", true},
    {"#3", "noinline", false},
    {"noinline \"pony.generated\"", "", false},
    {"#0", "", true},
  };

  for(const auto& [inner_attrs, call_attrs, inlined] : cases)
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "define void @inner(ptr %t, ptr %b) " + inner_attrs + " {\n" +
      call_method("t", "\"pony.noalloc\"") +
      "  ret void\n"
      "}\n"
      "define available_externally void @start(ptr %b) #0 {\n"
      "  call void @inner(ptr @one_inst, ptr %b) " + call_attrs + "\n"
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %ctx) #1 {\n"
      "  %b = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  call void @start(ptr %b) #2\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_inline_held();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_FALSE(has_call("caller", "start"));
    EXPECT_EQ(!inlined, has_call("caller", "inner"))
      << inner_attrs << " " << call_attrs;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsSecondStageHasOwnLimit)
{
  // The first stage inlines the call with the stale marker. Only the second
  // stage inlines the helper calls, so they can't use up the inline limit of
  // the first. There are more of them than the second stage's limit. start is
  // available_externally so that the pass doesn't process it before caller.
  std::string ir = std::string(KNOWN_RECEIVER_IR) + one_insts(70);

  for(const char* def :
    {"@helper(ptr %t, ptr %b) #3", "@stale(ptr %t, ptr %b) #5"})
    ir += std::string("define void ") + def + " {\n" +
      call_method("t", "\"pony.noalloc\"") +
      "  ret void\n"
      "}\n";

  ir += "define available_externally void @start(ptr %b) #0 {\n";

  for(int i = 0; i < 70; i++)
    ir += "  call void @helper(ptr @inst" + std::to_string(i) + ", ptr %b)\n";

  ir +=
    "  call void @stale(ptr @one_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @caller(ptr %ctx) #1 {\n"
    "  %b = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @start(ptr %b) #2\n"
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  run_inline_held();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("caller", "start"));
  EXPECT_FALSE(has_call("caller", "stale"));
  EXPECT_EQ(6u, count_calls("caller", "helper"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsRechecksInlineLimit)
{
  // Each of start_a and start_b needs its helper calls inlined to resolve their
  // recorded calls, and the inline limit is too low for both.
  std::string ir = std::string(KNOWN_RECEIVER_IR) + one_insts(40);

  for(const char* name : {"a", "b"})
  {
    std::string helper = std::string("@helper_") + name;
    ir += "define void " + helper + "(ptr %t, ptr %b) #3 {\n" +
      call_method("t", "\"pony.recorded_call\"=\"m\"") +
      "  ret void\n"
      "}\n"
      "define available_externally void @start_" + name + "(ptr %b) #0 {\n";

    for(int i = 0; i < 40; i++)
      ir += "  call void " + helper + "(ptr @inst" + std::to_string(i) +
        ", ptr %b)\n";

    ir +=
      "  ret void\n"
      "}\n";
  }

  ir +=
    "define internal void @caller(ptr %b) #1 {\n"
    "  call void @start_a(ptr %b) #2\n"
    "  call void @start_b(ptr %b) #2\n"
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  run_inline_held();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  // The pass either inlines everything that a start function needs or leaves
  // the start function alone.
  EXPECT_FALSE(has_call("caller", "start_a"));
  EXPECT_FALSE(has_call("caller", "helper_a"));
  EXPECT_TRUE(has_call("caller", "start_b"));
  EXPECT_FALSE(has_call("caller", "helper_b"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsConstantReleaseTooLarge)
{
  // Resolving start's recorded calls would inline more than the pass inlines
  // into one function, so the pass doesn't release start.
  std::string ir = std::string(KNOWN_RECEIVER_IR) +
    "define void @helper(ptr %t, ptr %b) #3 {\n" +
    padding(400) +
    call_method("t", "\"pony.recorded_call\"=\"m\"") +
    "  ret void\n"
    "}\n"
    "define available_externally void @start(ptr %b) #0 {\n";

  for(int i = 0; i < 25; i++)
    ir += "  call void @helper(ptr @one_inst, ptr %b)\n";

  ir +=
    "  ret void\n"
    "}\n"
    "define internal void @caller(ptr %b) #1 {\n"
    "  call void @start(ptr %b) #2\n"
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  run_inline_held();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(has_call("caller", "start"));
  EXPECT_FALSE(has_call("caller", "helper"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsLeavesReleaseToCallers)
{
  // LLVM inlines middle into caller, which can then release start itself.
  // Releasing start in middle first makes middle too large to inline. LLVM
  // never inlines a user-noinline middle, so the pass releases start there. The
  // other noinline middles are only held until a later pass.
  const std::pair<const char*, bool> cases[] = {
    {"#0", false},
    {"noinline \"pony.held_inline\"=\"\" \"pony.noalloc\" \"pony.generated\"",
      false},
    {"#4", false},
    {"noinline \"pony.noalloc\" \"pony.generated\"", true},
  };

  for(const auto& [attrs, released] : cases)
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "define void @helper(ptr %t, ptr %b) #3 {\n" +
      padding(200) +
      call_method("t", "\"pony.recorded_call\"=\"m\"") +
      "  ret void\n"
      "}\n"
      "define available_externally void @start(ptr %t, ptr %b) #0 {\n"
      "  call void @helper(ptr %t, ptr %b)\n"
      "  ret void\n"
      "}\n"
      "define void @middle(ptr %b) " + attrs + " {\n"
      "  call void @start(ptr @one_inst, ptr %b) #2\n"
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %b) #1 {\n"
      "  call void @middle(ptr %b)\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    llvm::CGSCCPassManager passes;
    passes.addPass(llvm::InlinerPass());
    add_inline_held(passes);
    passes.addPass(pony::ReleaseNoAllocFunctions());
    run_cgscc(std::move(passes));
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_EQ(!released, has_call("middle", "start")) << attrs;
    EXPECT_EQ(released, has_call("caller", "middle")) << attrs;
    EXPECT_EQ(!released, has_call("caller", "one_target")) << attrs;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsKeepsInlineableCallersSmall)
{
  // Inlining helper for the new object in middle can stop LLVM from inlining
  // middle.
  for(const char* attrs : {"#0", "\"pony.checked_only\" \"pony.generated\""})
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "define void @helper(ptr %t, ptr %b) #3 {\n" +
      call_method("t", "\"pony.noalloc\"") +
      "  ret void\n"
      "}\n"
      "define void @middle(ptr %ctx) " + attrs + " {\n"
      "  %b = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  call void @helper(ptr @one_inst, ptr %b)\n"
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %ctx) #1 {\n"
      "  call void @middle(ptr %ctx)\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_inline_held();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_TRUE(has_call("middle", "helper")) << attrs;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsUnreachablePhi)
{
  std::string ir = std::string(KNOWN_RECEIVER_IR) +
    "define internal void @caller(ptr %ctx, i1 %c) #1 {\n"
    "  ret void\n"
    "left:\n"
    "  br i1 %c, label %right, label %merge\n"
    "right:\n"
    "  br label %merge\n"
    "merge:\n"
    "  %fn = phi ptr [ @one_target, %left ], [ @two_target, %right ]\n"
    "  %new = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void %fn(ptr null, ptr %new) \"pony.noalloc\"\n"
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  run_second_stage();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(has_call("caller", "pony_alloc_small"));
  EXPECT_FALSE(has_call("caller", "one_target"));
  EXPECT_FALSE(has_call("caller", "two_target"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsUnresolvedInNoinlineHelper)
{
  // Nothing makes the call in helper direct, because the pass doesn't inline
  // helper. That's also true if helper itself decides the target.
  for(const char* tested : {"%p", "@one_inst"})
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "define void @helper(ptr %p, ptr %b) noinline \"pony.generated\" {\n"
      "  %tagged = icmp slt ptr " + tested + ", null\n"
      "  %t = select i1 %tagged, ptr @two_inst, ptr @one_inst\n" +
      call_method("t", "\"pony.recorded_call\"=\"m\"") +
      "  ret void\n"
      "}\n"
      "define available_externally void @start(ptr %p, ptr %b) #0 {\n"
      "  call void @helper(ptr %p, ptr %b)\n"
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %b) #1 {\n"
      "  call void @start(ptr @one_inst, ptr %b) #2\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_inline_held();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_TRUE(has_call("caller", "start")) << tested;
  }
}

namespace
{
struct RecordPreserved : llvm::PassInfoMixin<RecordPreserved>
{
  bool* all_preserved;
  // Whether the call graph has a call edge from caller to one_target.
  bool* has_call_edge;
  pony::InlineHeldCheckedTargets::Stage stage;

  RecordPreserved(bool* all_preserved, bool* has_call_edge,
    pony::InlineHeldCheckedTargets::Stage stage) :
    all_preserved(all_preserved), has_call_edge(has_call_edge), stage(stage)
  {}

  llvm::PreservedAnalyses run(llvm::LazyCallGraph::SCC& C,
    llvm::CGSCCAnalysisManager& AM, llvm::LazyCallGraph& CG,
    llvm::CGSCCUpdateResult& UR)
  {
    llvm::PreservedAnalyses PA =
      pony::InlineHeldCheckedTargets(stage).run(C, AM, CG, UR);
    *all_preserved &= PA.areAllPreserved();
    llvm::Module& M = *C.begin()->getFunction().getParent();
    auto* caller = CG.lookup(*M.getFunction("caller"));
    auto* target = CG.lookup(*M.getFunction("one_target"));

    if((caller != nullptr) && (target != nullptr) && caller->isPopulated())
    {
      const auto* edge = (*caller)->lookup(*target);
      *has_call_edge = (edge != nullptr) && edge->isCall();
    }

    return PA;
  }
};
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsResolvesCallWithoutInlining)
{
  // A call that could keep a new object becomes direct. One that passes only
  // the caller's argument stays as it is.
  const std::pair<const char*, bool> cases[] = {{"%new", true}, {"%b", false}};

  for(const auto& [arg, resolved] : cases)
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "define internal void @caller(ptr %ctx, ptr %b) #1 {\n"
      "  %new = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  %tagged = icmp slt ptr @one_inst, null\n"
      "  %fn = select i1 %tagged, ptr @two_target, ptr @one_target\n"
      "  call void %fn(ptr null, ptr " + arg + ") \"pony.noalloc\"\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    bool all_preserved = true;
    bool has_call_edge = false;
    run_cgscc(RecordPreserved(&all_preserved, &has_call_edge,
      pony::InlineHeldCheckedTargets::Stage::Second));
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_EQ(resolved, has_call("caller", "one_target")) << arg;
    EXPECT_EQ(!resolved, all_preserved) << arg;
    EXPECT_EQ(resolved, has_call_edge) << arg;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsNewObjectsDescriptor)
{
  // The pass finds the descriptor of a new object only if every path to the
  // load stores it.
  for(bool stored : {true, false})
  {
    const char* store = "  store volatile ptr @desc, ptr %b\n";
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "@desc = external constant ptr, !pony.descriptor !99\n"
      "define internal void @caller(i1 %p) #1 {\n"
      "  %b = call ptr @pony_alloc_small(ptr null, i32 0)\n" +
      (stored ? store : "") +
      "  br i1 %p, label %a, label %match\n"
      "a:\n" +
      (stored ? "" : store) +
      "  br label %match\n"
      "match:\n"
      "  %desc = load ptr, ptr %b\n"
      "  %c = icmp eq ptr %desc, @desc\n"
      "  %r = select i1 %c, ptr @one_inst, ptr @two_inst\n" +
      call_method("r", "\"pony.noalloc\"") +
      "  ret void\n"
      "}\n"
      "!99 = !{}\n";
    parse(ir.c_str());
    run_second_stage();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs())) << stored;
    EXPECT_EQ(stored, has_call("caller", "one_target"));
    EXPECT_FALSE(has_call("caller", "two_target")) << stored;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsJoinedObjectsDescriptors)
{
  // The pass finds the target if the test has the same result for both
  // objects.
  const std::tuple<const char*, const char*, const char*> cases[] = {
    // The descriptor of the second object, the test and the target.
    {"@desc", "icmp eq ptr %desc, @desc", "one_target"},
    {"@other_desc", "icmp eq ptr %desc, @number_desc", "two_target"},
    {"@other_desc", "icmp eq ptr %desc, @desc", nullptr},
    // The bits are 2 and 6.
    {"@other_desc", "trunc i64 %bits to i1", "two_target"},
    {"@other_desc", "icmp eq i64 %bit, 2", "one_target"},
    {"@other_desc", "icmp ugt i64 %bits, 4", nullptr},
  };

  for(const auto& [second, test, target] : cases)
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "@desc = constant i64 2, !pony.descriptor !99\n"
      "@other_desc = constant i64 6, !pony.descriptor !99\n"
      "@number_desc = external constant ptr, !pony.descriptor !99\n"
      "define internal void @caller(i1 %p) #1 {\n"
      "entry:\n"
      "  %b = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @desc, ptr %b\n"
      "  br i1 %p, label %a, label %match\n"
      "a:\n"
      "  %b2 = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr " + second + ", ptr %b2\n"
      "  br label %match\n"
      "match:\n"
      "  %o = phi ptr [ %b2, %a ], [ %b, %entry ]\n"
      "  %desc = load ptr, ptr %o\n"
      "  %bits = load i64, ptr %desc\n"
      "  %bit = and i64 %bits, 2\n"
      "  %c = " + test + "\n"
      "  %r = select i1 %c, ptr @one_inst, ptr @two_inst\n" +
      call_method("r", "\"pony.noalloc\"") +
      "  ret void\n"
      "}\n"
      "!99 = !{}\n";
    parse(ir.c_str());
    run_second_stage();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

    for(const char* name : {"one_target", "two_target"})
      EXPECT_EQ((target != nullptr) && (std::string(name) == target),
        has_call("caller", name)) << second << " " << test << " " << name;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsFirstStageKeepsNewObjects)
{
  // Only the second stage finds the descriptor of a new object.
  using Pass = pony::InlineHeldCheckedTargets;

  for(auto stage : {Pass::Stage::First, Pass::Stage::Second})
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "@new_desc = available_externally constant %Desc "
        "{ ptr null, ptr @one_target }, !pony.descriptor !99\n"
      "define internal void @caller() #1 {\n"
      "  %b = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store volatile ptr @new_desc, ptr %b\n" +
      call_method("b", "\"pony.noalloc\"") +
      "  ret void\n"
      "}\n"
      "!99 = !{}\n";
    parse(ir.c_str());
    run_cgscc(Pass(stage));
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_EQ(stage == Pass::Stage::Second,
      has_call("caller", "one_target"));
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsResolvesAfterInlining)
{
  // The selects of start and helper together are too deep for one evaluation.
  // So the pass has to replace the argument of helper with a constant before it
  // inlines helper. The phi comes after many blocks of caller, which must not
  // count.
  auto selects = [](const char* arg)
  {
    std::string ir;
    std::string prev = arg;

    for(int i = 0; i < 4; i++)
    {
      std::string n = std::to_string(i);
      ir += "  %c" + n + " = icmp slt ptr " + prev + ", null\n"
        "  %v" + n + " = select i1 %c" + n +
        ", ptr @two_inst, ptr @one_inst\n";
      prev = "%v" + n;
    }

    return ir;
  };

  std::string ir = std::string(KNOWN_RECEIVER_IR) +
    "define void @helper(ptr %p, ptr %b, i1 %c) #3 {\n" +
    selects("%p") +
    "  br i1 %c, label %live, label %test\n"
    "live:\n"
    "  br label %merge\n"
    "test:\n"
    "  %tagged = icmp slt ptr %p, null\n"
    "  br i1 %tagged, label %number, label %object\n"
    "number:\n"
    "  br label %merge\n"
    "object:\n"
    "  br label %merge\n"
    "merge:\n"
    "  %t = phi ptr [ %v3, %live ], [ @two_inst, %number ], "
      "[ %v3, %object ]\n" +
    call_method("t", "\"pony.recorded_call\"=\"m\"") +
    "  ret void\n"
    "}\n"
    "define available_externally void @start(ptr %p, ptr %b, i1 %c) "
      "#0 {\n" +
    selects("%p") +
    "  call void @helper(ptr %v3, ptr %b, i1 %c)\n"
    "  ret void\n"
    "}\n"
    "define internal void @caller(ptr %b, i1 %c) #1 {\n"
    "entry:\n"
    "  br label %b0\n" +
    block_chain(3000) +
    "  call void @start(ptr @one_inst, ptr %b, i1 %c) #2\n"
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  run_inline_held();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("caller", "start"));
  EXPECT_FALSE(has_call("caller", "helper"));
  EXPECT_TRUE(has_call("caller", "one_target"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsKeepsTargetsSmall)
{
  // To release start in caller, the pass walks target, up to a number of
  // instructions. Releasing the calls in target first must not make it too
  // large for that.
  const char* user_noinline =
    "noinline \"pony.checked_only\" \"pony.virtual_target\"=\"vt\" "
    "\"pony.generated\"";
  const std::string receiver = "  %r = getelementptr i8, ptr %t, i64 0\n";
  // Only the second stage evaluates this one.
  const std::string tagged_receiver =
    "  %tagged = icmp slt ptr %t, null\n"
    "  %r = select i1 %tagged, ptr @two_inst, ptr %t\n";
  std::string pad_calls;

  for(int i = 0; i < 300; i++)
    pad_calls += "  call void @nop(ptr %b)\n";

  const char* plain = "\"pony.checked_only\" \"pony.generated\"";
  const std::string loads = padding(300);
  const std::tuple<const char*, const char*, std::string, std::string, bool>
    cases[] =
  {
    {"#4", "#1", receiver, loads, false},
    {user_noinline, "#1", receiver, loads, true},
    {user_noinline, "#1", receiver, pad_calls, true},
    {user_noinline, plain, receiver, loads, true},
    {user_noinline, plain, receiver, pad_calls, true},
    {user_noinline, "#1", tagged_receiver, loads, true},
  };

  for(const auto& [attr, caller_attrs, start_receiver, body, target_changes] :
    cases)
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "@g_desc = available_externally constant %Desc "
        "{ ptr null, ptr @target }\n"
      "@g_inst = available_externally constant %Obj { ptr @g_desc }\n"
      "define void @nop(ptr %b) noinline \"pony.generated\" {\n"
      "  ret void\n"
      "}\n"
      "define void @pick(ptr %p, ptr %b) #0 {\n" +
      body +
      "  %tagged = icmp slt ptr %p, null\n"
      "  %t = select i1 %tagged, ptr @two_inst, ptr @one_inst\n" +
      call_method("t", "\"pony.recorded_call\"=\"m\"") +
      "  ret void\n"
      "}\n"
      "define void @target(ptr %t, ptr %b) " + attr + " {\n"
      "  call void @pick(ptr @one_inst, ptr %b) #2\n"
      "  call void @pick(ptr @one_inst, ptr %b) #2\n"
      "  call void @pick(ptr @one_inst, ptr %b) #2\n"
      "  ret void\n"
      "}\n"
      "define available_externally void @start(ptr %t, ptr %b) #0 {\n" +
      start_receiver + call_method("r", "\"pony.recorded_call\"=\"m\"") +
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %b) " + caller_attrs + " {\n"
      "  call void @start(ptr @g_inst, ptr %b) #2\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_inline_held(2);
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_EQ(!target_changes, has_call("target", "pick")) << attr;
    EXPECT_FALSE(has_call("caller", "start"))
      << attr << " " << caller_attrs << start_receiver
      << body.substr(0, body.find('\n'));
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsReleasesThroughRecursion)
{
  // target and peer call each other. To release start in caller, the pass walks
  // both, so the call to forward in peer has to be released first. A change in
  // target must not hide that release from the analysis of caller.
  const std::string target =
    "define void @target(ptr %o) noinline \"pony.checked_only\" "
      "\"pony.generated\" {\n" +
    second_stage_change() +
    "  call void @peer(ptr %o)\n"
    "  ret void\n"
    "}\n";
  const std::string peer =
    "define void @peer(ptr %b) noinline \"pony.checked_only\" "
      "\"pony.generated\" {\n"
    "  call void @forward(ptr @one_inst, ptr %b) #2\n"
    "  call void @target(ptr %b)\n"
    "  ret void\n"
    "}\n";
  const std::string rest =
    "define available_externally void @forward(ptr %t, ptr %b) #0 {\n" +
    call_method("t", "\"pony.recorded_call\"=\"m\"") +
    "  ret void\n"
    "}\n"
    "define available_externally void @start(ptr %t, ptr %b) #0 {\n" +
    call_method("t", "\"pony.recorded_call\"=\"m\"") +
    "  call void @target(ptr %b)\n"
    "  ret void\n"
    "}\n";

  for(const std::string& callee : {"target", "peer"})
  {
    for(const std::string& cycle : {target + peer, peer + target})
    {
      std::string ir = std::string(KNOWN_RECEIVER_IR) + cycle + rest +
        "define internal void @caller(ptr %b) \"pony.checked_only\" "
          "\"pony.generated\" {\n"
        "  call void @start(ptr @one_inst, ptr %b) #2\n"
        "  call void @" + callee + "(ptr %b)\n"
        "  ret void\n"
        "}\n";
      parse(ir.c_str());
      run_inline_held();
      EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
      EXPECT_TRUE(has_call("target", "one_target"));
      EXPECT_FALSE(has_call("peer", "forward"));
      EXPECT_FALSE(has_call("caller", "start")) << callee << cycle;
    }
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsSkipsHelperOfReleasedCall)
{
  // The call to pick in target doesn't stop the walk of target for start in
  // caller, because it comes after a recorded call. The call in helper, which
  // the pass inlines after pick, must not stop it either. The walk has too few
  // steps for both target and big.
  std::string ir = std::string(KNOWN_RECEIVER_IR) +
    "@g_desc = available_externally constant %Desc { ptr null, ptr @target }\n"
    "@g_inst = available_externally constant %Obj { ptr @g_desc }\n"
    "define void @big(ptr %b) noinline \"pony.generated\" {\n" +
    padding(300) +
    "  ret void\n"
    "}\n"
    "define void @helper(ptr %t, ptr %b) #3 {\n" +
    call_method("t", "\"pony.recorded_call\"=\"m\"") +
    "  call void @big(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @pick(ptr %p, ptr %b) #0 {\n"
    "  %tagged = icmp slt ptr %p, null\n"
    "  %t = select i1 %tagged, ptr @two_inst, ptr @one_inst\n"
    "  call void @helper(ptr %t, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @target(ptr %t, ptr %b) noinline \"pony.checked_only\" "
      "\"pony.virtual_target\"=\"vt\" \"pony.generated\" {\n" +
    padding(300) +
    "  call void @pick(ptr @one_inst, ptr %b) #2\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @start(ptr %t, ptr %b) #0 {\n" +
    call_method("t", "\"pony.recorded_call\"=\"m\"") +
    "  ret void\n"
    "}\n"
    "define internal void @caller(ptr %b) \"pony.checked_only\" "
      "\"pony.generated\" {\n"
    "  call void @start(ptr @g_inst, ptr %b) #2\n"
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  run_inline_held();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("target", "pick"));
  EXPECT_FALSE(has_call("target", "helper"));
  EXPECT_TRUE(has_call("target", "big"));
  EXPECT_FALSE(has_call("caller", "start"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsFirstStageStepLimit)
{
  // Each value uses the one before it twice, so finding the receiver takes more
  // steps than the first stage has. Only the second stage finds it.
  std::string values =
    "  %a0 = insertvalue { ptr, ptr } poison, ptr @one_inst, 0\n";

  for(int i = 1; i <= 6; i++)
  {
    const std::string last = "%a" + std::to_string(i - 1);
    const std::string n = std::to_string(i);
    values += "  %e" + n + " = extractvalue { ptr, ptr } " + last + ", 0\n"
      "  %a" + n + " = insertvalue { ptr, ptr } " + last + ", ptr %e" + n +
      ", 0\n";
  }

  for(bool second_stage : {false, true})
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "define available_externally void @start(ptr %t, ptr %b) #0 {\n" +
      call_method("t", "\"pony.recorded_call\"=\"m\"") +
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %b) " +
        (second_stage ? "noinline " : "") +
        "\"pony.checked_only\" \"pony.generated\" {\n" + values +
      "  %t = extractvalue { ptr, ptr } %a6, 0\n"
      "  call void @start(ptr %t, ptr %b) #2\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_inline_held();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_EQ(!second_stage, has_call("caller", "start"));
  }
}

static const char* const USER_NOINLINE =
  " noinline \"pony.checked_only\" \"pony.generated\" ";

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsAnalyzesSimplifiedCallee)
{
  // LLVM can resolve the recorded call in target without the pass. The analysis
  // of caller has to use that, although the pass has changed target.
  const std::string calls[] = {
    "  %h = alloca ptr, align 8\n"
      "  store ptr @one_inst, ptr %h, align 8\n"
      "  %t = load ptr, ptr %h, align 8\n" +
      call_method("t", "\"pony.recorded_call\"=\"m\""),
    // The pass resolves this one first, because the call can keep %n.
    "  %c = icmp slt ptr @one_inst, null\n"
      "  %t = select i1 %c, ptr @two_inst, ptr @one_inst\n"
      "  %d = load ptr, ptr %t, align 8\n"
      "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
      "  %fn = load ptr, ptr %slot, align 8\n"
      "  call void %fn(ptr %t, ptr %n) \"pony.recorded_call\"=\"m\"\n",
  };

  for(const std::string& call : calls)
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "define void @target(ptr %b)" + USER_NOINLINE + "{\n" +
      second_stage_change() + call +
      "  ret void\n"
      "}\n"
      "define available_externally void @start(ptr %t, ptr %b) #0 {\n" +
      call_method("t", "\"pony.recorded_call\"=\"m\"") +
      "  call void @target(ptr %b)\n"
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %b) \"pony.checked_only\" "
        "\"pony.generated\" {\n"
      "  call void @start(ptr @one_inst, ptr %b) #2\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    llvm::CGSCCPassManager passes;
    add_inline_held(passes);
    passes.addPass(
      llvm::createCGSCCToFunctionPassAdaptor(llvm::InstCombinePass()));
    run_cgscc(std::move(passes));
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_TRUE(has_call("target", "one_target"));
    EXPECT_FALSE(has_call("caller", "start")) << call;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsKeepsDepthLimit)
{
  // With 7 helpers, the call chain from start is one call too long for the
  // analysis. A change in target must not release start in caller.
  for(int length : {6, 7})
  {
    std::string helpers;

    for(int i = 1; i <= length; i++)
    {
      helpers += "define void @h" + std::to_string(i) +
        "() noinline \"pony.generated\" {\n" +
        ((i < length) ?
          "  call void @h" + std::to_string(i + 1) + "()\n" : "") +
        "  ret void\n"
        "}\n";
    }

    std::string ir = std::string(KNOWN_RECEIVER_IR) + helpers +
      "define void @target()" + USER_NOINLINE + "{\n" +
      second_stage_change() +
      "  call void @h1()\n"
      "  ret void\n"
      "}\n"
      "define available_externally void @start(ptr %t, ptr %b) #0 {\n" +
      call_method("t", "\"pony.recorded_call\"=\"m\"") +
      "  call void @target()\n"
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %b) \"pony.checked_only\" "
        "\"pony.generated\" {\n"
      "  call void @start(ptr @one_inst, ptr %b) #2\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_inline_held();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_TRUE(has_call("target", "one_target"));
    EXPECT_EQ(length == 7, has_call("caller", "start")) << length;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsReleasesThroughCheckedCopy)
{
  // target calls the imported x, and the analysis walks the checked copy of x.
  // The pass can change target before it releases the call in the copy.
  const std::string target =
    std::string("define void @target(ptr %b)") + USER_NOINLINE + "{\n" +
    second_stage_change() +
    "  call void @x(ptr %b)\n"
    "  ret void\n"
    "}\n";
  const std::string copy =
    "define internal void @x.copy(ptr %b) noinline \"pony.checked_only\" "
      "\"pony.generated\" !pony.noalloc.checked_copy !0 {\n"
    "  call void @forward(ptr @one_inst, ptr %b) #2\n"
    "  ret void\n"
    "}\n";

  for(const std::string& order : {target + copy, copy + target})
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "@llvm.compiler.used = appending global [1 x ptr] [ptr @x.copy], "
        "section \"llvm.metadata\"\n" + order +
      "define available_externally void @x(ptr %b) noinline "
        "\"pony.generated\" {\n"
      "  call void @forward(ptr @one_inst, ptr %b) #2\n"
      "  ret void\n"
      "}\n"
      "define available_externally void @forward(ptr %t, ptr %b) #0 {\n" +
      call_method("t", "\"pony.recorded_call\"=\"m\"") +
      "  ret void\n"
      "}\n"
      "define available_externally void @start(ptr %t, ptr %b) #0 {\n"
      "  call void @target(ptr %b)\n" +
      call_method("t", "\"pony.recorded_call\"=\"m\"") +
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %b) \"pony.checked_only\" "
        "\"pony.generated\" {\n"
      "  call void @start(ptr @one_inst, ptr %b) #2\n"
      "  ret void\n"
      "}\n"
      "!0 = !{ptr @x}\n";
    parse(ir.c_str());
    run_inline_held();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_TRUE(has_call("target", "one_target"));
    EXPECT_FALSE(has_call("x.copy", "forward"));
    EXPECT_FALSE(has_call("caller", "start")) << order;
  }
}

TEST_F(NoAllocIRTest, ResolveCheckedCallsFindsTarget)
{
  // LLVM could inline a direct call here, and caller could then become too
  // large for LLVM to inline. So the call stays indirect until
  // ResolveCheckedCalls. LLVM drops the contents of the descriptor before that.
  const std::string ir = std::string(KNOWN_RECEIVER_IR) +
    "define internal void @caller(ptr %b) \"pony.noalloc\" "
      "\"pony.generated\" {\n"
    "  %tagged = icmp slt ptr @one_inst, null\n"
    "  %t = select i1 %tagged, ptr @two_inst, ptr @one_inst\n" +
    call_method("t", "\"pony.recorded_call\"=\"m\"") +
    "  ret void\n"
    "}\n";

  for(bool keep : {false, true})
  {
    parse(ir.c_str());

    if(keep)
      run<pony::KeepImportedConstants>();

    run_inline_held();
    EXPECT_FALSE(has_call("caller", "one_target"));
    run<llvm::EliminateAvailableExternallyPass>();
    run<pony::ResolveCheckedCalls>();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_EQ(keep, has_call("caller", "one_target"));

    // The pass must leave the imported constants without contents, because the
    // other package defines them.
    for(const llvm::GlobalVariable& global : module->globals())
      EXPECT_EQ(global.getName() == "keep", global.hasInitializer())
        << global.getName().str();
  }
}

TEST_F(NoAllocIRTest, ResolveCheckedCallsRemovesInlinedCallMarkers)
{
  // HeapToStack inlines the constructor of an object that it moves to the
  // stack. It can do that before this pass, as in done, or in this pass, as in
  // caller.
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "declare void @f()\n"
    "define void @create(ptr %this) noinline \"pony.generated\" "
      "!pony.second_stage !1 {\n"
    "  store i64 3, ptr %this\n"
    "  call void @f() \"pony.second_stage_call\"\n"
    "  ret void\n"
    "}\n"
    "define void @done() \"pony.generated\" {\n"
    "  call void @f() \"pony.second_stage_call\"\n"
    "  ret void\n"
    "}\n"
    "define i64 @caller() \"pony.generated\" {\n"
    "  %o = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  call void @create(ptr %o) \"pony.newcall\"\n"
    "  %r = load i64, ptr %o\n"
    "  ret i64 %r\n"
    "}\n"
    "!1 = !{i32 1}\n");
  run<pony::ResolveCheckedCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_alloc("caller"));

  for(const char* name : {"create", "done", "caller"})
  {
    EXPECT_TRUE(has_call(name, "f")) << name;

    for(const llvm::Instruction& inst :
      llvm::instructions(*module->getFunction(name)))
    {
      const auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      EXPECT_FALSE((call != nullptr) &&
        call->hasFnAttr("pony.second_stage_call")) << name;
    }
  }
}

TEST_F(NoAllocIRTest, ImportedConstantsSkipsConstants)
{
  // LLVM can have removed an imported constant, or can have left its contents
  // in place. The pass must not change a constant that still has its contents.
  parse(
    "@gone = available_externally constant i64 1\n"
    "@left = available_externally constant i64 2\n"
    "define i64 @caller() \"pony.noalloc\" \"pony.generated\" {\n"
    "  %r = load volatile i64, ptr @left\n"
    "  ret i64 %r\n"
    "}\n");
  run<pony::KeepImportedConstants>();
  EXPECT_GT(module->global_size(), 2u);
  module->getGlobalVariable("gone")->eraseFromParent();
  run<pony::ResolveCheckedCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  ASSERT_EQ(1u, module->global_size());

  const llvm::GlobalVariable* left = module->getGlobalVariable("left");
  ASSERT_NE(nullptr, left);
  EXPECT_TRUE(left->hasInitializer());
  EXPECT_TRUE(left->hasAvailableExternallyLinkage());
}

TEST_F(NoAllocIRTest, KeepImportedConstantsNeedsCheckedFunction)
{
  const std::pair<const char*, bool> cases[] = {
    {"", false},
    {"\"pony.noalloc\" ", true},
    {"\"pony.virtual_target\"=\"vt\" ", true},
  };

  for(const auto& [attribute, keeps] : cases)
  {
    parse((std::string(KNOWN_RECEIVER_IR) +
      "define void @caller() " + attribute + "\"pony.generated\" {\n"
      "  ret void\n"
      "}\n").c_str());
    const size_t before = module->global_size();
    run<pony::KeepImportedConstants>();
    EXPECT_EQ(keeps, module->global_size() > before) << attribute;
  }
}

TEST_F(NoAllocIRTest, ResolveCheckedCallsFindsInlinedTarget)
{
  // The pass inlines helper because of the first call, which can keep the new
  // object. It doesn't make the second call direct, because that call can't
  // keep anything.
  auto call_choice = [](const std::string& n, const std::string& arg)
  {
    return "  %d" + n + " = load ptr, ptr %t, align 8\n"
      "  %slot" + n + " = getelementptr inbounds i8, ptr %d" + n + ", i64 8\n"
      "  %fn" + n + " = load ptr, ptr %slot" + n + ", align 8\n"
      "  call void %fn" + n + "(ptr %t, ptr " + arg + ") \"pony.noalloc\"\n";
  };

  std::string ir = std::string(KNOWN_RECEIVER_IR) +
    "define void @helper(ptr %p, ptr %b) #3 {\n"
    "  %tagged = icmp slt ptr %p, null\n"
    "  %t = select i1 %tagged, ptr @two_inst, ptr @one_inst\n" +
    call_choice("1", "%b") + call_choice("2", "null") +
    "  ret void\n"
    "}\n"
    "define internal void @caller() #1 {\n"
    "  %b = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  call void @helper(ptr @one_inst, ptr %b)\n"
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  run_second_stage();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_EQ(1u, count_calls("caller", "one_target"));
  run<pony::ResolveCheckedCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_EQ(2u, count_calls("caller", "one_target"));
}

TEST_F(NoAllocIRTest, ResolveCheckedCallsPromotesAfterFold)
{
  // helper only keeps the new object of caller if %k is a tagged number. If %k
  // is an object, HeapToStack has to run again on caller, also if other code
  // can call helper or if NoAllocCheck doesn't check caller.
  const std::pair<const char*, bool> receivers[] = {
    {"  %k = call ptr @pony_alloc_small(ptr null, i32 0)\n", false},
    {"  %k = load ptr, ptr %p\n", true},
  };

  for(const auto& [receiver, allocates] : receivers)
  {
    for(const char* linkage : {"internal ", ""})
    {
      for(const char* check :
        {"", "\"pony.noalloc\"", "\"pony.virtual_target\"=\"vt\""})
      {
        parse((std::string(
          "declare ptr @pony_alloc_small(ptr, i32)\n"
          "declare void @keeper(ptr)\n"
          "define void @caller(ptr %p) ") + check + " \"pony.generated\" {\n"
          "  %b = call ptr @pony_alloc_small(ptr null, i32 0)\n"
          "  call void @between(ptr %p, ptr %b)\n"
          "  ret void\n"
          "}\n"
          "define " + linkage + "void @between(ptr %p, ptr %b) noinline "
            "\"pony.generated\" {\n"
          "  call void @helper(ptr %p, ptr %b)\n"
          "  ret void\n"
          "}\n"
          "define " + linkage + "void @helper(ptr %p, ptr %b) noinline "
            "\"pony.generated\" {\n" + receiver +
          "  %tagged = icmp slt ptr %k, null\n"
          "  br i1 %tagged, label %keep, label %done\n"
          "keep:\n"
          "  call void @keeper(ptr %b)\n"
          "  br label %done\n"
          "done:\n"
          "  ret void\n"
          "}\n").c_str());
        run<pony::ResolveCheckedCalls>();
        EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
        EXPECT_EQ(allocates, has_call("helper", "keeper"))
          << receiver << linkage << check;
        EXPECT_EQ(allocates, has_call("caller", "pony_alloc_small"))
          << receiver << linkage << check;
      }
    }
  }
}

TEST_F(NoAllocIRTest, ResolveCheckedCallsPromotesCalleesFirst)
{
  // helper stores the new object of caller in an object of its own. HeapToStack
  // counts that as keeping it until the object of helper is on the stack.
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "declare void @keeper(ptr)\n"
    "define i64 @caller() \"pony.noalloc\" \"pony.generated\" {\n"
    "  %b = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  store i64 7, ptr %b\n"
    "  %r = call i64 @helper(ptr %b)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @helper(ptr %b) noinline \"pony.generated\" {\n"
    "  %k = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  %h = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  store ptr %b, ptr %h\n"
    "  %tagged = icmp slt ptr %k, null\n"
    "  br i1 %tagged, label %keep, label %done\n"
    "keep:\n"
    "  call void @keeper(ptr %h)\n"
    "  br label %done\n"
    "done:\n"
    "  %f = load ptr, ptr %h\n"
    "  %n = load i64, ptr %f\n"
    "  ret i64 %n\n"
    "}\n");
  run<pony::ResolveCheckedCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_alloc("helper"));
  EXPECT_TRUE(has_call("caller", "helper"));
  EXPECT_FALSE(has_alloc("caller"));
}

TEST_F(NoAllocIRTest, ResolveCheckedCallsOnlyChangesGeneratedFunctions)
{
  // There is no test to fold in unused. LLVM has already removed what kept its
  // object.
  for(const bool generated : {true, false})
  {
    const std::string attribute = generated ? "\"pony.generated\" " : "";
    parse((
      "declare ptr @pony_alloc_small(ptr, i32)\n"
      "declare void @keeper()\n"
      "define i64 @unused() " + attribute + "{\n"
      "  %b = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store i64 7, ptr %b\n"
      "  %n = load i64, ptr %b\n"
      "  ret i64 %n\n"
      "}\n"
      "define void @tests(ptr %p) " + attribute + "{\n"
      "  %k = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store ptr %k, ptr %p\n"
      "  %tagged = icmp slt ptr %k, null\n"
      "  br i1 %tagged, label %keep, label %done\n"
      "keep:\n"
      "  call void @keeper()\n"
      "  br label %done\n"
      "done:\n"
      "  ret void\n"
      "}\n").c_str());
    run<pony::ResolveCheckedCalls>();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_EQ(!generated, has_alloc("unused"));
    EXPECT_EQ(!generated, has_call("tests", "keeper"));
  }
}

TEST_F(NoAllocIRTest, ResolveCheckedCallsPromotesInCopy)
{
  // The pass gives root a copy of held. Only the case for a tagged number keeps
  // %b, so neither function can have it on the heap.
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "declare void @keeper(ptr)\n"
    "define i64 @held() noinline noduplicate noipa \"pony.held_checked\" "
      "\"pony.virtual_target\"=\"vt\" \"pony.generated\" {\n"
    "  %k = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  %b = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  store i64 7, ptr %b\n"
    "  %tagged = icmp slt ptr %k, null\n"
    "  br i1 %tagged, label %keep, label %done\n"
    "keep:\n"
    "  call void @keeper(ptr %b)\n"
    "  br label %done\n"
    "done:\n"
    "  %r = load i64, ptr %b\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @root() \"pony.noalloc\" \"pony.generated\" {\n"
    "  %r = call i64 @held()\n"
    "  ret i64 %r\n"
    "}\n");
  run<pony::ResolveCheckedCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(has_call("root", "held.noalloc_checked_copy"));
  EXPECT_FALSE(has_alloc("held.noalloc_checked_copy"));
  EXPECT_FALSE(has_alloc("held"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsLeavesCallThatAddsObject)
{
  // start creates an object and passes it to read, which stays uninlined. In
  // caller, HeapToStack can inspect only a copy of read. If it can't, inlining
  // start would add an allocation to caller. The first stage inlines start
  // anyway, because a literal argument could make that code unreachable.
  const std::string empty = "{\n  ret void\n}\n";
  const std::string recorded =
    "{\n  call void %f(ptr %b, ptr %b) \"pony.recorded_call\"=\"m\"\n"
    "  ret void\n}\n";
  const std::string recorded_captures_n =
    "{\n  call void %f(ptr %n, ptr %b) \"pony.recorded_call\"=\"m\"\n"
    "  ret void\n}\n";
  const std::string object = "  %n = call ptr @pony_alloc_small(ptr null, "
    "i32 0)\n";
  const std::string direct = "  call void @read(ptr %n, ptr %b, ptr %b)\n";
  const std::string direct_const_other =
    "  call void @read(ptr %n, ptr null, ptr null)\n";
  const std::string indirect =
    "  %rd = load ptr, ptr %p, align 8\n"
    "  %rslot = getelementptr inbounds i8, ptr %rd, i64 8\n"
    "  %rfn = load ptr, ptr %rslot, align 8\n"
    "  call void %rfn(ptr %n, ptr %b, ptr %b) \"pony.recorded_call\"=\"m\"\n";
  const std::string delegates =
    "{\n  call void %f(ptr %n, ptr null, ptr null) \"pony.noalloc\"\n"
    "  ret void\n}\n";
  // Only the second stage finds the target of a call on the second receiver.
  const std::pair<std::string, bool> receivers[] = {
    {"  %t = getelementptr i8, ptr @one_inst, i64 0\n", true},
    {"  %tagged = icmp slt ptr %p, null\n"
      "  %t = select i1 %tagged, ptr @two_inst, ptr @one_inst\n", false},
  };
  const std::tuple<std::string, std::string, std::string, bool> cases[] = {
    {object + direct, empty, "", false},
    {object + direct, empty, empty, true},
    // ResolveCheckedCalls lets HeapToStack inspect a \noalloc\ copy that
    // exposes a recorded call without redirecting; %n isn't captured when %f
    // and %b are constants.
    {object + direct_const_other, empty, recorded, true},
    // read.copy captures %n through the recorded call.
    {object + direct_const_other, empty, recorded_captures_n, false},
    // read.copy captures non-constant %f and %b.
    {object + direct, empty, recorded, false},
    // The function that read.copy calls can keep the object.
    {object + "  call void @read(ptr %n, ptr null, ptr null) "
      "\"pony.noalloc\"\n", empty, delegates, false},
    {object + indirect, empty, "", false},
    {object + indirect, empty, empty, true},
    // read can keep only a global here.
    {object + "  store ptr %n, ptr %b, align 8\n"
      "  call void @read(ptr @one_inst, ptr null, ptr null)\n", empty, "",
      true},
    {"  call void @read(ptr %b, ptr %b, ptr %b)\n", empty, "", true},
    {object + "  call void @plain(ptr %n, ptr %b)\n", empty, "", true},
    {object + "  call void @plain(ptr %n, ptr %b) noinline\n", empty, "",
      false},
    // The call to declared can't be inlined, but it can run declared.copy.
    {object + "  call void @declared(ptr %n, ptr %b)\n", empty, "", false},
  };

  for(const auto& [receiver, first_stage] : receivers)
  {
    for(const auto& [calls, body, copy, released] : cases)
    {
      const std::string attrs = std::string("noinline \"pony.generated\" ") +
        ((copy == delegates) ? "" : "\"pony.noalloc\" ");
      std::string ir = std::string(KNOWN_RECEIVER_IR) +
        "@read_desc = available_externally constant %Desc "
          "{ ptr null, ptr @read }\n"
        "@read_inst = available_externally constant %Obj { ptr @read_desc }\n"
        "declare void @declared(ptr, ptr) \"pony.generated\"\n"
        "define internal void @declared.copy(ptr %n, ptr %b) "
          "\"pony.generated\" !pony.noalloc.checked_copy !{ptr @declared} {\n"
        "  store ptr %n, ptr %b, align 8\n"
        "  ret void\n"
        "}\n"
        "define void @plain(ptr %n, ptr %b) \"pony.generated\" {\n"
        "  store ptr %n, ptr %b, align 8\n"
        "  ret void\n"
        "}\n"
        "define available_externally void @read(ptr %n, ptr %f, ptr %b) " +
          attrs + body +
        (copy.empty() ? "" :
          "define internal void @read.copy(ptr %n, ptr %f, ptr %b) " + attrs +
            "!pony.noalloc.checked_copy !{ptr @read} " + copy) +
        "define available_externally void @start(ptr %p, ptr %b) #0 {\n" +
        receiver +
        call_method("t", "\"pony.recorded_call\"=\"m\"") + calls +
        "  ret void\n"
        "}\n"
        "define internal void @caller(ptr %b) #1 {\n"
        "  call void @start(ptr @read_inst, ptr %b) #2\n"
        "  ret void\n"
        "}\n";
      parse(ir.c_str());
      run_inline_held();
      EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
      EXPECT_EQ(!first_stage && !released, has_call("caller", "start"))
        << receiver << calls << copy;
    }
  }

  // Non-inspectable imported \noalloc\ targets (noipa or pony.needs_ffi) must
  // not resolve to their checked copies in InlineHeldCheckedTargets. Use a
  // pony.noalloc indirect call so check_recorded_call and the direct
  // pony.needs_ffi skip do not mask resolve_target_body.
  const std::string indirect_const_other =
    "  %rd = load ptr, ptr %p, align 8\n"
    "  %rslot = getelementptr inbounds i8, ptr %rd, i64 8\n"
    "  %rfn = load ptr, ptr %rslot, align 8\n"
    "  call void %rfn(ptr %n, ptr null, ptr null) \"pony.noalloc\"\n";
  const std::pair<const char*, bool> attr_cases[] = {
    {"", false},
    {"noipa", true},
    {"\"pony.needs_ffi\"", true},
  };
  for(const auto& [extra_attr, kept_held] : attr_cases)
  {
    SCOPED_TRACE(extra_attr);
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "@read_desc = available_externally constant %Desc "
        "{ ptr null, ptr @read }\n"
      "@read_inst = available_externally constant %Obj { ptr @read_desc }\n"
      "define available_externally void @read(ptr %n, ptr %f, ptr %b) "
        "noinline \"pony.generated\" \"pony.noalloc\" " +
        std::string(extra_attr) + " {\n  ret void\n}\n"
      "define internal void @read.copy(ptr %n, ptr %f, ptr %b) "
        "noinline \"pony.generated\" \"pony.noalloc\" "
        "!pony.noalloc.checked_copy !{ptr @read} {\n  ret void\n}\n"
      "define available_externally void @start(ptr %p, ptr %b) #0 {\n"
      "  %tagged = icmp slt ptr %p, null\n"
      "  %t = select i1 %tagged, ptr @two_inst, ptr @one_inst\n" +
      call_method("t", "\"pony.recorded_call\"=\"m\"") +
      object + indirect_const_other +
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %b) #1 {\n"
      "  call void @start(ptr @read_inst, ptr %b) #2\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_inline_held();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_EQ(kept_held, has_call("caller", "start"));
  }

  // Once capture analysis enters an imported \noalloc\ copy that exposes a
  // recorded call (either directly or through a clean wrapper), it must
  // resolve only inspectable imported \noalloc\ copies and exact local
  // definitions (matching ResolveCheckedCalls), not .noalloc_version or
  // non-\noalloc\ checked copies; a clean copy still resolves all of them.
  const std::tuple<const char*, bool, bool> nested_cases[] = {
    {"local_vt", false, false},
    {"local_vt", true, true},
    {"imp_vt", false, false},
    {"imp_vt", true, true},
    {"imp_inner", true, false},
    {"imp_inner_noipa", true, true},
    {"local_clean", true, false},
  };
  for(bool through_wrapper : {false, true})
  {
    for(const auto& [callee, with_recorded, kept_held] : nested_cases)
    {
      SCOPED_TRACE(std::string(through_wrapper ? "wrap_" : "root_") +
        callee + (with_recorded ? "_rec" : "_clean"));
      std::string ir = std::string(KNOWN_RECEIVER_IR) +
        "@sink = global ptr null\n"
        "define void @local_vt(ptr %n) noinline \"pony.generated\" "
          "\"pony.virtual_target\"=\"vt\" {\n"
        "  store ptr %n, ptr @sink, align 8\n"
        "  ret void\n"
        "}\n"
        "define internal void @local_vt.noalloc_version(ptr %n) noinline "
          "\"pony.generated\" !pony.noalloc.version !{ptr @local_vt} {\n"
        "  ret void\n"
        "}\n"
        "define internal void @local_clean(ptr %n) noinline "
          "\"pony.generated\" {\n"
        "  %v = load i8, ptr %n, align 1\n"
        "  ret void\n"
        "}\n"
        "declare void @imp_vt(ptr) noinline \"pony.generated\"\n"
        "define internal void @imp_vt.copy(ptr %n) noinline "
          "\"pony.generated\" !pony.noalloc.checked_copy !{ptr @imp_vt} {\n"
        "  ret void\n"
        "}\n"
        "declare void @imp_inner(ptr) noinline \"pony.generated\" "
          "\"pony.noalloc\"\n"
        "define internal void @imp_inner.copy(ptr %n) noinline "
          "\"pony.generated\" \"pony.noalloc\" "
          "!pony.noalloc.checked_copy !{ptr @imp_inner} {\n"
        "  %v = load i8, ptr %n, align 1\n"
        "  ret void\n"
        "}\n"
        "declare void @imp_inner_noipa(ptr) noinline noipa "
          "\"pony.generated\" \"pony.noalloc\"\n"
        "define internal void @imp_inner_noipa.copy(ptr %n) noinline "
          "\"pony.generated\" \"pony.noalloc\" "
          "!pony.noalloc.checked_copy !{ptr @imp_inner_noipa} {\n"
        "  ret void\n"
        "}\n"
        "define available_externally void @read(ptr %n, ptr %f, ptr %b) "
          "noinline \"pony.generated\" \"pony.noalloc\" {\n  ret void\n}\n"
        "define internal void @read.copy(ptr %n, ptr %f, ptr %b) noinline "
          "\"pony.generated\" \"pony.noalloc\" "
          "!pony.noalloc.checked_copy !{ptr @read} {\n"
        "  call void @" + std::string(callee) + "(ptr %n)\n" +
        (with_recorded ?
          "  call void %f(ptr %b, ptr %b) \"pony.recorded_call\"=\"m\"\n" :
          "") +
        "  ret void\n"
        "}\n"
        "define internal void @wrap(ptr %n, ptr %f, ptr %b) noinline "
          "\"pony.generated\" {\n"
        "  call void @read(ptr %n, ptr %f, ptr %b)\n"
        "  call void @read(ptr %n, ptr %f, ptr %b)\n"
        "  ret void\n"
        "}\n"
        "define available_externally void @start(ptr %p, ptr %b) #0 {\n"
        "  %tagged = icmp slt ptr %p, null\n"
        "  %t = select i1 %tagged, ptr @two_inst, ptr @one_inst\n" +
        call_method("t", "\"pony.recorded_call\"=\"m\"") + object +
        (through_wrapper ?
          "  call void @wrap(ptr %n, ptr null, ptr null)\n" :
          direct_const_other) +
        "  ret void\n"
        "}\n"
        "define internal void @caller(ptr %b) #1 {\n"
        "  call void @start(ptr @one_inst, ptr %b) #2\n"
        "  ret void\n"
        "}\n";
      parse(ir.c_str());
      run_inline_held();
      EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
      EXPECT_EQ(kept_held, has_call("caller", "start"));
    }
  }

  // When F itself is an imported \noalloc, noinline\ checked copy that exposes
  // a recorded call, Stage::Second capture analysis must not resolve
  // .noalloc_version or non-\noalloc\ checked copies (unlike a local
  // \noalloc\ function), while target-reach stepping still resolves
  // PONY_ATTR_HELD_CHECKED and detached imported targets (holding calls whose
  // detached target still has a recorded call).
  for(bool exposed_copy : {false, true})
  {
    SCOPED_TRACE(exposed_copy ? "exposed_copy" : "local_fn");
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "@sink = global ptr null\n"
      "declare void @orig_caller(ptr, ptr) noinline \"pony.generated\" "
        "\"pony.noalloc\"\n"
      "define void @local_vt(ptr %n) noinline \"pony.generated\" "
        "\"pony.virtual_target\"=\"vt\" {\n"
      "  store ptr %n, ptr @sink, align 8\n"
      "  ret void\n"
      "}\n"
      "define internal void @local_vt.noalloc_version(ptr %n) noinline "
        "\"pony.generated\" !pony.noalloc.version !{ptr @local_vt} {\n"
      "  ret void\n"
      "}\n"
      "declare void @detached_bad(ptr) noinline \"pony.generated\"\n"
      "define internal void @detached_bad.copy(ptr %f) noinline "
        "\"pony.generated\" !pony.noalloc.checked_copy !{ptr @detached_bad} {\n"
      "  call void %f(ptr null, ptr null) \"pony.recorded_call\"=\"m\"\n"
      "  ret void\n"
      "}\n"
      "define available_externally void @start(ptr %p, ptr %b) #0 {\n"
      "  %tagged = icmp slt ptr %p, null\n"
      "  %t = select i1 %tagged, ptr @two_inst, ptr @one_inst\n" +
      call_method("t", "\"pony.recorded_call\"=\"m\"") + object +
      "  call void @local_vt(ptr %n)\n"
      "  ret void\n"
      "}\n"
      "define available_externally void @calls_bad(ptr %f) #0 {\n"
      "  call void @detached_bad(ptr %f) \"pony.noalloc\"\n"
      "  ret void\n"
      "}\n" +
      (exposed_copy ?
        "define internal void @caller(ptr %f, ptr %b) noinline "
          "\"pony.checked_only\" \"pony.generated\" \"pony.noalloc\" "
          "!pony.noalloc.checked_copy !{ptr @orig_caller} {\n"
        "  call void %f(ptr %b, ptr %b) \"pony.recorded_call\"=\"m\"\n"
        "  call void @calls_bad(ptr %f) #2\n" :
        "define internal void @caller(ptr %f, ptr %b) #1 {\n") +
      "  call void @start(ptr @one_inst, ptr %b) #2\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_inline_held();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_EQ(exposed_copy, has_call("caller", "start"));

    if(exposed_copy)
    {
      EXPECT_TRUE(has_call("caller", "calls_bad"));
      EXPECT_TRUE(kept("caller", "calls_bad"));
    }
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsSecondStageKeepsFirstLimit)
{
  // The first stage inlines 64 calls. The second stage has its own limit, but
  // caller doesn't allocate, so it leaves the other calls.
  std::string calls;

  for(int i = 0; i < 70; i++)
    calls += "  call void @held(ptr %b)\n";

  std::string ir = std::string(KNOWN_RECEIVER_IR) +
    "define available_externally void @held(ptr %b) #4 {\n"
    "  ret void\n"
    "}\n"
    "define internal void @caller(ptr %b) #1 {\n" + calls +
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  run_inline_held();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_EQ(6u, count_calls("caller", "held"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsSecondStageKeepsReleaseLimit)
{
  // The first stage leaves some calls to pick because of its limits, and they
  // don't stop the analysis of start in caller. If the second stage released
  // them, that analysis would stop at target.
  const std::string object = "  %n = call ptr @pony_alloc_small(ptr null, "
    "i32 0)\n";
  const std::string kept = object +
    "  store ptr %n, ptr %b, align 8\n";
  auto repeat = [](int count, const std::string& call)
  {
    std::string calls;

    for(int i = 0; i < count; i++)
      calls += call;

    return calls;
  };
  const std::pair<std::string, unsigned> targets[] = {
    {repeat(70, "  call void @pick(ptr %b) #2\n"), 6},
    // The second stage inlines the other calls to held, because they can keep
    // the new object.
    {object + repeat(70, "  call void @held(ptr %n)\n") +
      "  call void @pick(ptr %b) #2\n", 1},
    // pick doesn't keep the new object.
    {kept + repeat(70, "  call void @pick(ptr %n) #2\n"), 6},
  };

  for(const auto& [calls, left] : targets)
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "define available_externally void @held(ptr %b) #4 {\n"
      "  ret void\n"
      "}\n"
      "define void @leaf(ptr %b) noinline \"pony.generated\" {\n"
      "  ret void\n"
      "}\n"
      "define void @pick(ptr %b) #0 {\n"
      "  call void @leaf(ptr %b) \"pony.recorded_call\"=\"m\"\n"
      "  ret void\n"
      "}\n"
      "define void @target(ptr %b) #1 {\n" + calls +
      "  ret void\n"
      "}\n"
      "define available_externally void @start(ptr %t, ptr %b) #0 {\n"
      "  call void @target(ptr %b)\n" +
      call_method("t", "\"pony.recorded_call\"=\"m\"") +
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %b) \"pony.checked_only\" "
        "\"pony.generated\" {\n"
      "  call void @start(ptr @one_inst, ptr %b) #2\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_inline_held();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_EQ(0u, count_calls("target", "held"));
    EXPECT_EQ(left, count_calls("target", "pick")) << calls;
    EXPECT_FALSE(has_call("caller", "start")) << calls;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsSecondStageKeepsMarkedCall)
{
  // The first stage inlines the calls to small and leaves the call to big. The
  // analysis of start in caller skips big while the call has its marker, and
  // has too few steps for both target and big.
  std::string calls;

  for(int i = 0; i < 64; i++)
    calls += "  call void @small(ptr %n) #2\n";

  std::string ir = std::string(KNOWN_RECEIVER_IR) +
    "@g_desc = available_externally constant %Desc { ptr null, ptr @target }\n"
    "@g_inst = available_externally constant %Obj { ptr @g_desc }\n"
    "define void @small(ptr %n) #0 {\n"
    "  ret void\n"
    "}\n"
    "define void @big(ptr %n, ptr %b) #0 {\n" + padding(400) +
    "  ret void\n"
    "}\n"
    "define void @target(ptr %t, ptr %b) noinline \"pony.checked_only\" "
      "\"pony.virtual_target\"=\"vt\" \"pony.generated\" {\n" +
    padding(150) +
    "  %n = call ptr @pony_alloc_small(ptr null, i32 0)\n" + calls +
    "  call void @big(ptr %n, ptr %b) #2\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @start(ptr %t, ptr %b) #0 {\n" +
    call_method("t", "\"pony.recorded_call\"=\"m\"") +
    "  ret void\n"
    "}\n"
    "define internal void @caller(ptr %b) \"pony.checked_only\" "
      "\"pony.generated\" {\n"
    "  call void @start(ptr @g_inst, ptr %b) #2\n"
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  run_inline_held();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(has_tr_attr("target", "big"));
  EXPECT_FALSE(has_call("caller", "start"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsSecondStageWaitsForFirst)
{
  // Inlining a helper splits the SCC of f and g, so the first stage leaves one
  // of them for the next run of the passes. If the second stage released the
  // call to pick there first, the analysis of start in caller would stop at it.
  const std::string fixed =
    "define void @pick(ptr %t, ptr %b) #0 {\n"
    "  call void @one_target(ptr %t, ptr %b) \"pony.recorded_call\"=\"m\"\n"
    "  ret void\n"
    "}\n";
  const std::string forwards =
    "define void @pick(ptr %t, ptr %b) #0 {\n" +
    call_method("t", "\"pony.recorded_call\"=\"m\"") +
    "  ret void\n"
    "}\n";
  const std::string object =
    "  %n = call ptr @pony_alloc_small(ptr null, i32 0)\n";
  const std::pair<std::string, std::string> cases[] = {
    {fixed, "  call void @pick(ptr @one_inst, ptr %b) #2\n"},
    {forwards, "  call void @pick(ptr @one_inst, ptr %b) #2\n"},
    {forwards, object + "  call void @pick(ptr @one_inst, ptr %n) #2\n"},
  };

  for(const auto& [pick, call] : cases)
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) + pick;

    for(const auto& [name, peer] : {std::pair("f", "g"), std::pair("g", "f")})
    {
      const std::string fn = name;
      ir += "define void @" + fn + "(ptr %b) #1 {\n"
        "  call void @" + fn + "_helper(ptr %b)\n" + call +
        "  call void @" + peer + "(ptr %b)\n"
        "  ret void\n"
        "}\n"
        "define void @" + fn + "_helper(ptr %b) #4 {\n"
        "  call void @" + fn + "(ptr %b)\n"
        "  ret void\n"
        "}\n";
    }

    ir += "define available_externally void @start(ptr %t, ptr %b) #0 {\n"
      "  call void @f(ptr %b)\n" +
      call_method("t", "\"pony.recorded_call\"=\"m\"") +
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %b) \"pony.checked_only\" "
        "\"pony.generated\" {\n"
      "  call void @start(ptr @one_inst, ptr %b) #2\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_inline_held();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_FALSE(has_call("caller", "start")) << pick << call;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsSecondStageKeepsSizeLimit)
{
  // The first stage stops at its limit on the number of inlined instructions.
  std::string calls;

  for(int i = 0; i < 60; i++)
    calls += "  call void @pick(ptr %n) #2\n";

  std::string ir = std::string(KNOWN_RECEIVER_IR) +
    "define void @leaf(ptr %b) noinline \"pony.generated\" {\n"
    "  ret void\n"
    "}\n"
    "define void @pick(ptr %b) #0 {\n" + padding(180) +
    "  call void @leaf(ptr %b) \"pony.recorded_call\"=\"m\"\n"
    "  ret void\n"
    "}\n"
    "define internal void @caller(ptr %b) #1 {\n"
    "  %n = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  store ptr %n, ptr %b, align 8\n" + calls +
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  run_first_stage();
  unsigned left = count_calls("caller", "pick");
  EXPECT_LT(0u, left);
  EXPECT_GT(60u, left);
  run_second_stage();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_EQ(left, count_calls("caller", "pick"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsSecondStageReleasesKeptObjects)
{
  // The first stage releases 64 of these calls. The others keep the new object
  // on the heap, so the second stage releases them, although the analysis of a
  // caller could go past them.
  std::string calls;

  for(int i = 0; i < 70; i++)
    calls += "  call void @start(ptr @one_inst, ptr %n) #2\n";

  std::string ir = std::string(KNOWN_RECEIVER_IR) +
    "define void @start(ptr %p, ptr %b) #0 {\n"
    "  %tagged = icmp slt ptr %p, null\n"
    "  %t = select i1 %tagged, ptr @two_inst, ptr @one_inst\n" +
    call_method("t", "\"pony.noalloc\"") +
    "  ret void\n"
    "}\n"
    "define internal void @caller() #1 {\n"
    "  %n = call ptr @pony_alloc_small(ptr null, i32 0)\n" + calls +
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  run_inline_held();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("caller", "start"));
  EXPECT_EQ(70u, count_calls("caller", "one_target"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsReleasesFoldedReceiver)
{
  // The first stage inlines flag. If caller allocates, InstCombine then folds
  // the select before the second stage runs, so the rules of the first stage
  // are enough to release start, even if the first stage used all of its limit.
  std::string held;

  for(int i = 0; i < 63; i++)
    held += "  call i1 @flag(ptr %b)\n";

  for(const char* object :
    {"", "  %n = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  store ptr null, ptr %n, align 8\n"})
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "define available_externally i1 @flag(ptr %b) #4 {\n"
      "  ret i1 false\n"
      "}\n"
      "define void @start(ptr %t, ptr %b) #0 {\n" +
      call_method("t", "\"pony.recorded_call\"=\"m\"") +
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %b) #1 {\n" + object + held +
      "  %c = call i1 @flag(ptr %b)\n"
      "  %t = select i1 %c, ptr @two_inst, ptr @one_inst\n"
      "  call void @start(ptr %t, ptr %b) #2\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_inline_held();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_FALSE(has_call("caller", "flag")) << object;
    EXPECT_FALSE(has_call("caller", "start")) << object;
    EXPECT_TRUE(has_call("caller", "one_target")) << object;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsSplitsSCC)
{
  // Inlining helper splits the SCC of caller and helper. HeapToStack has to run
  // on the part that has caller.
  std::string ir = std::string(KNOWN_RECEIVER_IR) +
    "define internal void @exact(ptr %t, ptr %b) noinline "
      "\"pony.generated\" {\n"
    "  ret void\n"
    "}\n"
    "@exact_desc = internal constant %Desc { ptr null, ptr @exact }\n"
    "@exact_inst = internal constant %Obj { ptr @exact_desc }\n"
    "define internal void @helper(ptr %t, ptr %b, i1 %c) "
      "\"pony.generated\" {\n"
    "entry:\n" +
    call_method("t", "\"pony.noalloc\"") +
    "  br i1 %c, label %again, label %done\n"
    "again:\n"
    "  call void @caller(i1 false)\n"
    "  br label %done\n"
    "done:\n"
    "  ret void\n"
    "}\n"
    "define internal void @caller(i1 %c) #1 {\n"
    "  %b = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  call void @helper(ptr @exact_inst, ptr %b, i1 %c)\n"
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  run_inline_held();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("caller", "helper"));
  EXPECT_FALSE(has_call("caller", "pony_alloc_small"));
}

TEST_F(NoAllocIRTest, ResolveCheckedCallsRemovesSecondStage)
{
  parse(
    "define void @f() !pony.second_stage !0 {\n"
    "  call void @f() \"pony.second_stage_call\"\n"
    "  ret void\n"
    "}\n"
    "!0 = !{i32 0}\n");
  run<pony::ResolveCheckedCalls>();
  llvm::Function* f = module->getFunction("f");
  EXPECT_FALSE(f->hasMetadata("pony.second_stage"));
  const auto& call = llvm::cast<llvm::CallBase>(f->getEntryBlock().front());
  EXPECT_FALSE(call.hasFnAttr("pony.second_stage_call"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsKeepsReleasedCalleesOut)
{
  // To release start in caller, the pass walks target. That walk goes past the
  // calls to pick and pick2 without going into them. After the pass releases
  // those calls, the walk must not go into the functions that pick and pick2
  // call.
  const char* attrs = "noinline \"pony.checked_only\" "
    "\"pony.virtual_target\"=\"vt\" \"pony.generated\"";
  const std::string big_call = "  call void @big(ptr %q, ptr %b)\n";
  const std::string big_method =
    "  %bd = load ptr, ptr %q, align 8\n"
    "  %bslot = getelementptr inbounds i8, ptr %bd, i64 8\n"
    "  %bfn = load ptr, ptr %bslot, align 8\n"
    "  call void %bfn(ptr %q, ptr %b) \"pony.noalloc\"\n";

  for(const std::string& call : {big_call, big_method})
  {
    for(int visits : {1, 2})
    {
      std::string ir = std::string(KNOWN_RECEIVER_IR) +
        "@g_desc = available_externally constant %Desc "
          "{ ptr null, ptr @target }\n"
        "@g_inst = available_externally constant %Obj { ptr @g_desc }\n"
        "@big_desc = available_externally constant %Desc "
          "{ ptr null, ptr @big }\n"
        "@big_inst = available_externally constant %Obj { ptr @big_desc }\n"
        "define void @big(ptr %q, ptr %b) noinline \"pony.generated\" {\n" +
        padding(300) +
        "  ret void\n"
        "}\n"
        "define void @pick(ptr %p, ptr %q, ptr %b) #0 {\n" + call +
        "  %tagged = icmp slt ptr %p, null\n"
        "  %t = select i1 %tagged, ptr @two_inst, ptr @one_inst\n" +
        call_method("t", "\"pony.recorded_call\"=\"m\"") +
        "  ret void\n"
        "}\n"
        "define void @pick2(ptr %p, ptr %q, ptr %b) #0 {\n"
        "  call void @big2(ptr %b)\n"
        "  %tagged = icmp slt ptr %p, null\n"
        "  %t = select i1 %tagged, ptr @two_inst, ptr @one_inst\n" +
        call_method("t", "\"pony.recorded_call\"=\"m\"") +
        "  ret void\n"
        "}\n"
        "define void @big2(ptr %b) noinline \"pony.generated\" {\n" +
        padding(300) +
        "  ret void\n"
        "}\n"
        "define void @target(ptr %t, ptr %b) " + attrs + " {\n"
        "  call void @pick(ptr @one_inst, ptr @big_inst, ptr %b) #2\n"
        "  call void @pick2(ptr @one_inst, ptr @big_inst, ptr %b) #2\n"
        "  ret void\n"
        "}\n"
        "define available_externally void @start(ptr %t, ptr %b) #0 {\n" +
        call_method("t", "\"pony.recorded_call\"=\"m\"") +
        "  ret void\n"
        "}\n"
        "define internal void @caller(ptr %b) #1 {\n"
        "  call void @start(ptr @g_inst, ptr %b) #2\n"
        "  ret void\n"
        "}\n";
      parse(ir.c_str());
      run_inline_held(visits);
      EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
      EXPECT_FALSE(has_call("target", "pick")) << call;
      EXPECT_FALSE(has_call("target", "pick2")) << call;
      EXPECT_TRUE(has_call("target", "big")) << call;
      EXPECT_FALSE(has_call("caller", "start")) << call << visits;
    }
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsKeepsMergedCalleesOut)
{
  // LLVM merges the calls to big that came with the two calls to pick. The walk
  // of target for start in caller still must not go into big.
  std::string ir = std::string(KNOWN_RECEIVER_IR) +
    "@g_desc = available_externally constant %Desc { ptr null, ptr @target }\n"
    "@g_inst = available_externally constant %Obj { ptr @g_desc }\n"
    "define void @big(ptr %b) noinline \"pony.generated\" {\n" +
    padding(300) +
    "  ret void\n"
    "}\n"
    "define void @pick(ptr %p, ptr %b) #0 {\n"
    "  call void @big(ptr %b)\n"
    "  %tagged = icmp slt ptr %p, null\n"
    "  %t = select i1 %tagged, ptr @two_inst, ptr @one_inst\n" +
    call_method("t", "\"pony.recorded_call\"=\"m\"") +
    "  ret void\n"
    "}\n"
    "define void @target(ptr %t, ptr %b) noinline \"pony.checked_only\" "
      "\"pony.virtual_target\"=\"vt\" \"pony.generated\" {\n"
    "  %c = load volatile i1, ptr %b\n"
    "  br i1 %c, label %left, label %right\n"
    "left:\n"
    "  call void @pick(ptr @one_inst, ptr %b) #2\n"
    "  br label %done\n"
    "right:\n"
    "  call void @pick(ptr @one_inst, ptr %b) #2\n"
    "  br label %done\n"
    "done:\n" +
    padding(250) +
    "  ret void\n"
    "}\n"
    "define available_externally void @start(ptr %t, ptr %b) #0 {\n" +
    call_method("t", "\"pony.recorded_call\"=\"m\"") +
    "  ret void\n"
    "}\n"
    "define internal void @caller(ptr %b) #1 {\n"
    "  call void @start(ptr @g_inst, ptr %b) #2\n"
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  llvm::CGSCCPassManager passes;
  add_inline_held(passes);
  passes.addPass(llvm::createCGSCCToFunctionPassAdaptor(llvm::SimplifyCFGPass(
    llvm::SimplifyCFGOptions().hoistCommonInsts(true))));
  run_cgscc(std::move(passes));
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("target", "pick"));
  EXPECT_EQ(1u, count_calls("target", "big"));
  EXPECT_FALSE(has_call("caller", "start"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsReleasesThroughConstantArgument)
{
  // The pass inlines forward into target, because that call can keep the new
  // object on the heap. The analysis of start in middle can resolve the
  // recorded call in forward itself, so the change must not hold start.
  std::string ir = std::string(KNOWN_RECEIVER_IR) +
    "@g_desc = available_externally constant %Desc { ptr null, ptr @target }\n"
    "@g_inst = available_externally constant %Obj { ptr @g_desc }\n"
    "define void @forward(ptr %t, ptr %b) #0 {\n" +
    call_method("t", "\"pony.recorded_call\"=\"m\"") +
    "  ret void\n"
    "}\n"
    "define void @target(ptr %t, ptr %o) noinline \"pony.checked_only\" "
      "\"pony.virtual_target\"=\"vt\" \"pony.generated\" {\n"
    "  %b = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  call void @forward(ptr @one_inst, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @start(ptr %t, ptr %b) #0 {\n" +
    call_method("t", "\"pony.recorded_call\"=\"m\"") +
    "  ret void\n"
    "}\n"
    "define void @middle(ptr %b) \"pony.checked_only\" \"pony.generated\" {\n"
    "  call void @start(ptr @g_inst, ptr %b) #2\n"
    "  ret void\n"
    "}\n"
    "define internal void @caller(ptr %b) #1 {\n"
    "  call void @middle(ptr %b)\n"
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  run_inline_held();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("target", "forward"));
  EXPECT_TRUE(has_call("target", "one_target"));
  EXPECT_FALSE(has_call("middle", "start"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsFollowsResolvedCalls)
{
  // The second stage makes the call to deep in target direct. The analysis of
  // start in middle has to follow that call. It stops at the call in deep.
  // HeapToStack doesn't run between the stages here, because InstCombine, which
  // runs before it, would already have made the call direct.
  std::string ir = std::string(KNOWN_RECEIVER_IR) +
    "@var = external global ptr\n"
    "@deep_desc = constant %Desc { ptr null, ptr @deep }\n"
    "@deep_inst = constant %Obj { ptr @deep_desc }\n"
    "define void @deep(ptr %p, ptr %b) noinline \"pony.generated\" {\n"
    "  %t = load ptr, ptr @var, align 8\n" +
    call_method("t", "\"pony.recorded_call\"=\"m\"") +
    "  ret void\n"
    "}\n"
    "define void @target()" + USER_NOINLINE + "{\n"
    "  %b = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  %null = icmp eq ptr @deep_inst, null\n"
    "  %t = select i1 %null, ptr @two_inst, ptr @deep_inst\n" +
    call_method("t", "\"pony.noalloc\"") +
    "  ret void\n"
    "}\n"
    "define available_externally void @start(ptr %t, ptr %b) #0 {\n" +
    call_method("t", "\"pony.recorded_call\"=\"m\"") +
    "  call void @target()\n"
    "  ret void\n"
    "}\n"
    "define void @middle(ptr %b) \"pony.checked_only\" \"pony.generated\" {\n"
    "  call void @start(ptr @one_inst, ptr %b) #2\n"
    "  ret void\n"
    "}\n"
    "define internal void @caller(ptr %b) #1 {\n"
    "  call void @middle(ptr %b)\n"
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  using Pass = pony::InlineHeldCheckedTargets;
  llvm::CGSCCPassManager passes;
  passes.addPass(Pass(Pass::Stage::First));
  passes.addPass(Pass(Pass::Stage::Second));
  run_cgscc(std::move(passes));
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(has_call("target", "deep"));
  EXPECT_TRUE(has_call("middle", "start"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsNestedTupleInserts)
{
  // LLVM splits the load of a nested tuple from a local into one insertvalue
  // for each scalar, some with two indices.
  const char* unpack[] = {
    "  %i = extractvalue { { ptr, ptr }, i64 } %p, 0\n"
      "  %t = extractvalue { ptr, ptr } %i, 0\n"
      "  %b = extractvalue { ptr, ptr } %i, 1\n",
    "  %t = extractvalue { { ptr, ptr }, i64 } %p, 0, 0\n"
      "  %b = extractvalue { { ptr, ptr }, i64 } %p, 0, 1\n",
  };

  for(const char* extracts : unpack)
  {
    for(const char* receiver : {"one", "two"})
    {
      std::string ir = std::string(KNOWN_RECEIVER_IR) +
        "define available_externally void @start({ { ptr, ptr }, i64 } %p) #0 "
        "{\n" + extracts +
        call_method("t", "\"pony.recorded_call\"=\"m\"") +
        "  ret void\n"
        "}\n"
        "define internal void @caller(ptr %b) #1 {\n"
        "  %x = insertvalue { { ptr, ptr }, i64 } poison, ptr @" + receiver +
          "_inst, 0, 0\n"
        "  %y = insertvalue { { ptr, ptr }, i64 } %x, ptr %b, 0, 1\n"
        "  %z = insertvalue { { ptr, ptr }, i64 } %y, i64 100, 1\n"
        "  call void @start({ { ptr, ptr }, i64 } %z) #2\n"
        "  ret void\n"
        "}\n";
      parse(ir.c_str());
      run_inline_held();
      EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
      EXPECT_FALSE(has_call("caller", "start")) << ir;
      EXPECT_TRUE(has_call("caller",
        (std::string(receiver) + "_target").c_str())) << ir;
    }
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsReleasesPastMarkedCall)
{
  // The pass inlines helper into target. After a recorded call, the analysis of
  // start in middle goes past the marked call in helper, so the change must not
  // hold start.
  std::string ir = std::string(KNOWN_RECEIVER_IR) +
    "@var = external global ptr\n"
    "@g_desc = available_externally constant %Desc { ptr null, ptr @target }\n"
    "@g_inst = available_externally constant %Obj { ptr @g_desc }\n"
    "define void @helper(ptr %p, ptr %b) #3 {\n"
    "  %m = load ptr, ptr @var, align 8\n"
    "  %md = load ptr, ptr %m, align 8\n"
    "  %mslot = getelementptr inbounds i8, ptr %md, i64 8\n"
    "  %mfn = load ptr, ptr %mslot, align 8\n"
    "  call void %mfn(ptr %m, ptr null) #6\n"
    "  %tagged = icmp slt ptr %p, null\n"
    "  %t = select i1 %tagged, ptr @two_inst, ptr @one_inst\n" +
    call_method("t", "\"pony.noalloc\"") +
    "  ret void\n"
    "}\n"
    "define void @target(ptr %t, ptr %o)" + USER_NOINLINE + "{\n"
    "  %b = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  call void @helper(ptr @one_inst, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @start(ptr %t, ptr %b) #0 {\n" +
    call_method("t", "\"pony.recorded_call\"=\"m\"") +
    "  ret void\n"
    "}\n"
    "define void @middle(ptr %b) \"pony.checked_only\" \"pony.generated\" {\n"
    "  call void @start(ptr @g_inst, ptr %b) #2\n"
    "  ret void\n"
    "}\n"
    "define internal void @caller(ptr %b) #1 {\n"
    "  call void @middle(ptr %b)\n"
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  run_inline_held();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("target", "helper"));
  EXPECT_FALSE(has_call("middle", "start"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsLeavesUnkeptObjects)
{
  // None of the calls keeps the new object %o. keep_field keeps another object,
  // and keep_second keeps the other tuple element. HeapToStack moves %o to the
  // stack before the second stage, so the second stage must not change target.
  // Inlining the calls would make target too large for the analysis of start in
  // caller.
  const std::string field =
    "  %f = load ptr, ptr %o, align 8\n"
    "  call void @keep_field(ptr @one_inst, ptr %f)\n";
  const std::string tuple =
    "  %p = insertvalue { ptr, i64 } { ptr poison, i64 1 }, ptr %o, 0\n"
    "  call void @helper(ptr @one_inst, { ptr, i64 } %p, ptr %b)\n";
  const std::string other_element =
    "  %p = insertvalue { ptr, ptr } { ptr poison, ptr @one_inst }, ptr %o, 0\n"
    "  call void @keep_second(ptr @one_inst, { ptr, ptr } %p, ptr %b)\n";

  const std::string field_of_field =
    "  %f = load ptr, ptr %o, align 8\n"
    "  %g = load ptr, ptr %f, align 8\n"
    "  call void @keep_field(ptr @one_inst, ptr %g)\n";
  const std::string embedded_field =
    "  %f = load ptr, ptr %o, align 8\n"
    "  %g = getelementptr inbounds i8, ptr %f, i64 8\n"
    "  call void @keep_field(ptr @one_inst, ptr %g)\n";
  // Only simplification after inlining shows that the argument isn't %o.
  const std::string other_arm =
    "  %f = call i64 @zero(ptr %b)\n"
    "  %g = icmp eq i64 %f, 0\n"
    "  %p = select i1 %g, ptr %b, ptr %o\n"
    "  call void @keep_field(ptr @one_inst, ptr %p)\n";

  for(const std::string& call : {field, tuple, other_element, field_of_field,
    embedded_field, other_arm})
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "@var = external global ptr\n"
      "@g_desc = available_externally constant %Desc "
        "{ ptr null, ptr @target }\n"
      "@g_inst = available_externally constant %Obj { ptr @g_desc }\n"
      "define void @helper(ptr %t, { ptr, i64 } %p, ptr %b) #3 {\n" +
      padding(200) + call_method("t", "\"pony.noalloc\"") +
      "  ret void\n"
      "}\n"
      "define available_externally i64 @zero(ptr %b) #4 {\n"
      "  ret i64 0\n"
      "}\n"
      "define void @keep_field(ptr %t, ptr %b) #3 {\n" +
      padding(200) +
      "  store ptr %b, ptr @var, align 8\n" +
      call_method("t", "\"pony.noalloc\"") +
      "  ret void\n"
      "}\n"
      "define void @keep_second(ptr %t, { ptr, ptr } %p, ptr %b) #3 {\n" +
      padding(200) +
      "  %second = extractvalue { ptr, ptr } %p, 1\n"
      "  store ptr %second, ptr @var, align 8\n" +
      call_method("t", "\"pony.noalloc\"") +
      "  ret void\n"
      "}\n"
      "define void @target(ptr %t, ptr %b) noinline \"pony.checked_only\" "
        "\"pony.virtual_target\"=\"vt\" \"pony.generated\" {\n"
      "  %o = call ptr @pony_alloc_small(ptr null, i32 0)\n";
    std::string calls;

    for(int i = 0; i < 3; i++)
    {
      std::string copy = call;

      for(const char* name : {"%f", "%g", "%p"})
      {
        for(size_t at = copy.find(name); at != std::string::npos;
          at = copy.find(name, at + 3))
          copy.insert(at + 2, std::to_string(i));
      }

      calls += copy;
    }

    ir += calls +
      "  ret void\n"
      "}\n"
      "define available_externally void @start(ptr %t, ptr %b) #0 {\n" +
      call_method("t", "\"pony.recorded_call\"=\"m\"") +
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %b) #1 {\n"
      "  call void @start(ptr @g_inst, ptr %b) #2\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_inline_held();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_FALSE(has_call("target", "one_target")) << call;
    EXPECT_FALSE(has_call("caller", "start")) << call;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsTupleKeepsObject)
{
  // store_element stores the element at path. If that isn't the new object,
  // HeapToStack has already moved the object to the stack, and the second stage
  // has nothing to do.
  const std::string flat = "{ ptr, ptr }";
  const std::string nested = "{ i64, { ptr, ptr } }";
  const std::tuple<std::string, std::string, const char*, bool> cases[] = {
    {flat, "  %p = insertvalue { ptr, ptr } poison, ptr %o, 1\n", "1", true},
    {flat, "  %p = insertvalue { ptr, ptr } { ptr poison, ptr @one_inst }, "
      "ptr %o, 0\n", "1", false},
    {nested, "  %p = insertvalue { i64, { ptr, ptr } } poison, ptr %o, 1, 1\n",
      "1, 1", true},
    {nested, "  %p = insertvalue { i64, { ptr, ptr } } { i64 1, { ptr, ptr } "
      "{ ptr poison, ptr @one_inst } }, ptr %o, 1, 0\n", "1, 1", false},
    {flat, "  %q = insertvalue { ptr, ptr } poison, ptr %o, 1\n"
      "  %p = select i1 %c, { ptr, ptr } %q, { ptr, ptr } zeroinitializer\n",
      "1", true},
  };

  for(const auto& [type, tuple, path, inlined] : cases)
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "@var = external global ptr\n"
      "define void @store_element(ptr %t, " + type + " %p, ptr %b) #3 {\n"
      "  %e = extractvalue " + type + " %p, " + path + "\n"
      "  store ptr %e, ptr @var, align 8\n" +
      call_method("t", "\"pony.noalloc\"") +
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %b, i1 %c) #1 {\n"
      "  %o = call ptr @pony_alloc_small(ptr null, i32 0)\n" + tuple +
      "  call void @store_element(ptr @one_inst, " + type + " %p, ptr %b)\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_inline_held();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_EQ(!inlined, has_call("caller", "store_element")) << tuple;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsTupleOfUnkeptObject)
{
  // HeapToStack doesn't run first here. The second stage itself has to see that
  // read_element keeps no element of the tuple.
  for(bool stores : {false, true})
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "@var = external global ptr\n"
      "define void @read_element(ptr %t, { i64, { ptr, ptr } } %p, ptr %b) "
        "#3 {\n"
      "  %e = extractvalue { i64, { ptr, ptr } } %p, 1, 1\n" +
      (stores ? "  store ptr %e, ptr @var, align 8\n" :
        "  %x = load volatile i64, ptr %e, align 8\n") +
      call_method("t", "\"pony.noalloc\"") +
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %b) #1 {\n"
      "  %o = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  %p = insertvalue { i64, { ptr, ptr } } poison, ptr %o, 1, 1\n"
      "  call void @read_element(ptr @one_inst, { i64, { ptr, ptr } } %p, "
        "ptr %b)\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_second_stage();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_EQ(!stores, has_call("caller", "read_element"));
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsConstantInlineNeedsChoice)
{
  // helper could keep the new object. Inlining it helps if the target of its
  // call depends on the constant that caller passes.
  const std::tuple<const char*, const char*, bool> cases[] = {
    {"  %r = getelementptr i8, ptr %t, i64 0\n", "ptr @one_inst", true},
    {"  %r = getelementptr i8, ptr @one_inst, i64 0\n", "ptr @one_inst",
      false},
    {"  %tagged = icmp slt ptr %t, null\n"
      "  %r = select i1 %tagged, ptr @two_inst, ptr @one_inst\n",
      "ptr @one_inst", true},
    {"  %tagged = icmp slt ptr %t, null\n"
      "  %r = select i1 %tagged, ptr @two_inst, ptr @one_inst\n",
      "ptr %u", false},
  };

  for(const auto& [receiver, arg, inlined] : cases)
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "define available_externally void @helper(ptr %t, ptr %b) #3 {\n" +
      receiver + call_method("r", "\"pony.noalloc\"") +
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %u) #1 {\n"
      "  %b = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  call void @helper(" + arg + ", ptr %b)\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_inline_held();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_EQ(!inlined, has_call("caller", "helper")) << receiver << arg;
    EXPECT_EQ(inlined, has_call("caller", "one_target")) << receiver << arg;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsLeavesObjectsForCopies)
{
  // HeapToStack can't inspect an imported function. But ResolveCheckedCalls
  // redirects the calls to the copies, which don't keep the new object.
  auto imported = [](const std::string& name, const std::string& body,
    bool has_copy)
  {
    std::string ir = "define available_externally void @" + name +
      "(ptr %t, ptr %o, ptr %b) #0 " + body;

    if(has_copy)
      ir += "define internal void @" + name + ".copy(ptr %t, ptr %o, ptr %b) "
        "#0 !pony.noalloc.checked_copy !{ptr @" + name + "} " + body;

    return ir;
  };

  for(bool has_copy : {false, true})
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      imported("inner", "{\n  ret void\n}\n", has_copy) +
      imported("helper", "{\n" + call_method("t", "\"pony.noalloc\"") +
        "  call void @inner(ptr %t, ptr %o, ptr %b)\n"
        "  ret void\n"
        "}\n", true) +
      "define internal void @caller(ptr %b) #1 {\n"
      "  %o = call ptr @pony_alloc_small(ptr null, i32 0)\n"
      "  call void @helper(ptr @one_inst, ptr %o, ptr %b)\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_inline_held();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_EQ(has_copy, has_call("caller", "helper"));
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsObjectInHolder)
{
  // start gets the new object from a field of another new object. HeapToStack
  // moves the holder to the stack first. The pass then has to inline helper to
  // move the object.
  std::string ir = std::string(KNOWN_RECEIVER_IR) +
    "define void @helper(ptr %t, ptr %b) #3 {\n" +
    call_method("t", "\"pony.noalloc\"") +
    "  ret void\n"
    "}\n"
    "define available_externally void @start(ptr %h) #0 {\n"
    "  %f = getelementptr i8, ptr %h, i64 8\n"
    "  %x = load ptr, ptr %f, align 8\n"
    "  call void @helper(ptr @one_inst, ptr %x)\n"
    "  ret void\n"
    "}\n"
    "define internal void @caller() #1 {\n"
    "  %o = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  %h = call ptr @pony_alloc_small(ptr null, i32 0)\n"
    "  %f = getelementptr i8, ptr %h, i64 8\n"
    "  store ptr %o, ptr %f, align 8\n"
    "  call void @start(ptr %h) #2\n"
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  // HeapToStack can't inspect an imported function.
  module->getFunction("one_target")->setLinkage(
    llvm::GlobalValue::ExternalLinkage);
  run_inline_held();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("caller", "helper"));
  EXPECT_FALSE(has_call("caller", "pony_alloc_small"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsFloatingPoint)
{
  // 0.0 / 0.0 is a NaN. Its sign can be different when the program runs, so
  // the pass must not use it to choose a receiver.
  std::string ir = std::string(KNOWN_RECEIVER_IR) +
    "define void @start(ptr %p, ptr %b) #0 {\n"
    "  %tagged = icmp slt ptr %p, null\n"
    "  %x = select i1 %tagged, double 1.0, double 0.0\n"
    "  %nan = fdiv double %x, %x\n"
    "  %bits = bitcast double %nan to i64\n"
    "  %negative = icmp slt i64 %bits, 0\n"
    "  %t = select i1 %negative, ptr @two_inst, ptr @one_inst\n" +
    call_method("t", "\"pony.recorded_call\"=\"m\"") +
    "  ret void\n"
    "}\n"
    "define internal void @caller(ptr %b) #1 {\n"
    "  call void @start(ptr @one_inst, ptr %b) #2\n"
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  run_inline_held();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(has_call("caller", "start"));
  EXPECT_FALSE(has_call("caller", "one_target"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsKeepsIndirectCallersSmall)
{
  // The pass releases pick in target. Releasing start in middle too can make
  // middle too large for LLVM to inline into caller. That doesn't matter if
  // middle is user-noinline.
  const std::pair<const char*, bool> cases[] = {
    {"\"pony.checked_only\" \"pony.generated\"", false},
    {"#1", true},
  };

  for(const auto& [attrs, released] : cases)
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "define void @pick(ptr %p, ptr %b) #0 {\n"
      "  %tagged = icmp slt ptr %p, null\n"
      "  %t = select i1 %tagged, ptr @two_inst, ptr @one_inst\n" +
      call_method("t", "\"pony.recorded_call\"=\"m\"") +
      "  ret void\n"
      "}\n"
      "define void @target(ptr %b) noinline \"pony.checked_only\" "
        "\"pony.generated\" {\n"
      "  call void @pick(ptr @one_inst, ptr %b) #2\n"
      "  ret void\n"
      "}\n"
      "define available_externally void @start(ptr %b) #0 {\n"
      "  call void @target(ptr %b)\n"
      "  ret void\n"
      "}\n"
      "define void @middle(ptr %b) " + attrs + " {\n"
      "  call void @start(ptr %b) #2\n"
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %b) #1 {\n"
      "  call void @middle(ptr %b)\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_inline_held(2);
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_FALSE(has_call("target", "pick")) << attrs;
    EXPECT_EQ(!released, has_call("middle", "start")) << attrs;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsNoallocStep)
{
  // step makes a call on the constant that start passes on.
  std::string ir = std::string(KNOWN_RECEIVER_IR) +
    "@step_desc = available_externally constant %Desc { ptr null, ptr @step }\n"
    "@step_inst = available_externally constant %Obj { ptr @step_desc }\n"
    "define available_externally void @step(ptr %t, ptr %b) #0 {\n" +
    call_method("b", "\"pony.recorded_call\"=\"m\"") +
    "  ret void\n"
    "}\n"
    "define available_externally void @start(ptr %t, ptr %b, ptr %o) #0 {\n" +
    call_method("t", "\"pony.recorded_call\"=\"m\"") +
    "  ret void\n"
    "}\n"
    "define internal void @caller(ptr %o) #1 {\n"
    "  call void @start(ptr @step_inst, ptr @one_inst, ptr %o) #2\n"
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  run_inline_held();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("caller", "start"));
  EXPECT_FALSE(has_call("caller", "step"));
  EXPECT_TRUE(has_call("caller", "one_target"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsRecursiveHelpers)
{
  // Each helper passes its constant on to a recursive call, which stays. LLVM
  // can't inline self, because it calls itself.
  std::string ir = std::string(KNOWN_RECEIVER_IR) +
    "define void @self(ptr %t, ptr %b) #3 {\n" +
    call_method("t", "\"pony.noalloc\"") +
    "  call void @self(ptr %t, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @even(ptr %t, ptr %b) #3 {\n" +
    call_method("t", "\"pony.noalloc\"") +
    "  call void @odd(ptr %t, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @odd(ptr %t, ptr %b) #3 {\n" +
    call_method("t", "\"pony.noalloc\"") +
    "  call void @even(ptr %t, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define internal void @caller(ptr %ctx) #1 {\n"
    "  %b = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @self(ptr @one_inst, ptr %b)\n"
    "  call void @even(ptr @one_inst, ptr %b)\n"
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  run_inline_held();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_EQ(2u, count_calls("caller", "one_target"));
  EXPECT_EQ(1u, count_calls("caller", "self"));
  EXPECT_EQ(1u, count_calls("caller", "even"));
  EXPECT_EQ(0u, count_calls("caller", "odd"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsSelectOfEqualValues)
{
  std::string ir = std::string(KNOWN_RECEIVER_IR) +
    "define void @start(ptr %t, ptr %u, ptr %b, i1 %c) #0 {\n"
    "  %s = select i1 %c, ptr %t, ptr %u\n" +
    call_method("s", "\"pony.recorded_call\"=\"m\"") +
    "  ret void\n"
    "}\n"
    "define internal void @caller(ptr %b, i1 %c) #1 {\n"
    "  call void @start(ptr @one_inst, ptr @one_inst, ptr %b, i1 %c) #2\n"
    "  ret void\n"
    "}\n"
    "define internal void @differs(ptr %b, i1 %c) #1 {\n"
    "  call void @start(ptr @one_inst, ptr @two_inst, ptr %b, i1 %c) #2\n"
    "  ret void\n"
    "}\n"
    "@keep2 = constant [1 x ptr] [ptr @differs]\n";
  parse(ir.c_str());
  run_inline_held();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("caller", "start"));
  EXPECT_TRUE(has_call("caller", "one_target"));
  EXPECT_TRUE(has_call("differs", "start"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsReachableLoop)
{
  // latch and head are in a loop, and both are reachable, so the phi can have
  // either value. The cases list the blocks in a different order.
  const char* loops[] = {
    "  br i1 %c, label %head, label %merge\n"
    "head:\n"
    "  br i1 %c, label %latch, label %merge\n"
    "latch:\n"
    "  br i1 %e, label %head, label %merge\n",
    "  br i1 %c, label %enter, label %merge\n"
    "latch:\n"
    "  br i1 %e, label %head, label %merge\n"
    "head:\n"
    "  br i1 %c, label %latch, label %merge\n"
    "enter:\n"
    "  br label %head\n",
  };

  for(const char* loop : loops)
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "define void @start(ptr %b, i1 %c, i1 %e) #0 {\n"
      "entry:\n" +
      loop +
      "merge:\n"
      "  %t = phi ptr [ @one_inst, %head ], [ @two_inst, %latch ], "
        "[ @one_inst, %entry ]\n" +
      call_method("t", "\"pony.recorded_call\"=\"m\"") +
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %b, i1 %c, i1 %e) #1 {\n"
      "  call void @start(ptr %b, i1 %c, i1 %e) #2\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_inline_held();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_TRUE(has_call("caller", "start")) << loop;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsConstantInlineNeedsObject)
{
  // The pass inlines helper only if helper could keep the new object.
  const std::tuple<const char*, const char*, bool> cases[] = {
    {"ptr", "%b", true},
    {"ptr captures(none)", "%b", false},
    {"ptr", "null", false},
  };

  for(const auto& [param, arg, inlined] : cases)
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "define void @helper(ptr %t, " + param + " %b) #3 {\n" +
      call_method("t", "\"pony.noalloc\"") +
      "  ret void\n"
      "}\n"
      "define available_externally void @start(ptr %b) #0 {\n"
      "  call void @helper(ptr @one_inst, ptr " + arg + ")\n"
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %ctx) #1 {\n"
      "  %b = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  call void @start(ptr %b) #2\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    // HeapToStack doesn't run between the stages here. It would already have
    // moved an object that helper can't keep.
    run_first_stage();
    run_second_stage();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_FALSE(has_call("caller", "start")) << param << " " << arg;
    EXPECT_EQ(!inlined, has_call("caller", "helper")) << param << " " << arg;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsFirstStageIgnoresChoices)
{
  // The first stage releases start, because it doesn't evaluate the selects. If
  // it did, held would get a different constant in each call, and the analysis
  // of start would run out of steps.
  std::string ir = std::string(KNOWN_RECEIVER_IR) + one_insts(6) +
    "define available_externally void @held(ptr %t, ptr %b) #4 {\n" +
    padding(100) +
    "  ret void\n"
    "}\n"
    "define available_externally void @start(ptr %t, ptr %b) #0 {\n"
    "  %tagged = icmp slt ptr %t, null\n";

  for(int i = 0; i < 6; i++)
  {
    std::string n = std::to_string(i);
    ir += "  %k" + n + " = select i1 %tagged, ptr @two_inst, ptr @inst" + n +
      "\n  call void @held(ptr %k" + n + ", ptr %b)\n";
  }

  ir += call_method("t", "\"pony.recorded_call\"=\"m\"") +
    "  ret void\n"
    "}\n"
    "define internal void @caller(ptr %b) #1 {\n"
    "  call void @start(ptr @one_inst, ptr %b) #2\n"
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  run_inline_held();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("caller", "start"));
  EXPECT_TRUE(has_call("caller", "one_target"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsKnownInteger)
{
  std::string ir = std::string(KNOWN_RECEIVER_IR) +
    "define void @start({i1, i64} %c, ptr %b) #0 {\n"
    "  %first = extractvalue {i1, i64} %c, 0\n"
    "  %t = select i1 %first, ptr @one_inst, ptr @two_inst\n"
    "  %second = extractvalue {i1, i64} %c, 1\n"
    "  store volatile i64 %second, ptr %b\n" +
    call_method("t", "\"pony.recorded_call\"=\"m\"") +
    "  ret void\n"
    "}\n"
    "define internal void @caller(ptr %b, i64 %n) #1 {\n"
    "  %c = insertvalue {i1, i64} { i1 true, i64 poison }, i64 %n, 1\n"
    "  call void @start({i1, i64} %c, ptr %b) #2\n"
    "  ret void\n"
    "}\n";
  parse(ir.c_str());
  run_inline_held();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("caller", "start"));
  EXPECT_TRUE(has_call("caller", "one_target"));

  // The known element must not replace the whole tuple.
  llvm::Function* caller = module->getFunction("caller");
  llvm::Value* stored = nullptr;

  for(llvm::Instruction& inst : llvm::instructions(*caller))
  {
    if(auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst))
      stored = store->getValueOperand();
  }

  EXPECT_EQ(caller->getArg(1), stored);
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsKnownSwitch)
{
  // LLVM doesn't fold the tag test for a global, so only the pass can resolve
  // what the switch does. The tag of @one_inst is 0. LLVM would turn a switch
  // with one case into a branch.
  const std::pair<const char*, const char*> cases[] = {
    {"0", "one_target"},
    {"1", "two_target"},
  };

  for(const auto& [case_value, target] : cases)
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "define void @start(ptr %r, ptr %b) #0 {\n"
      "  %tagged = icmp slt ptr %r, null\n"
      "  %tag = zext i1 %tagged to i32\n"
      "  switch i32 %tag, label %other [ i32 " + case_value +
        ", label %match i32 7, label %seven ]\n"
      "match:\n"
      "  br label %merge\n"
      "other:\n"
      "  br label %merge\n"
      "seven:\n"
      "  br label %merge\n"
      "merge:\n"
      "  %t = phi ptr [ @one_inst, %match ], [ @two_inst, %other ], "
        "[ null, %seven ]\n" +
      call_method("t", "\"pony.recorded_call\"=\"m\"") +
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %b) #1 {\n"
      "  call void @start(ptr @one_inst, ptr %b) #2\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_inline_held();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_FALSE(has_call("caller", "start")) << case_value;

    for(const char* other : {"one_target", "two_target"})
      EXPECT_EQ(std::string(other) == target, has_call("caller", other))
        << case_value << " " << other;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsLongBlockChain)
{
  // Finding out that the phi's edge from the chain is dead walks back over the
  // chain. The walk has to stop at its limit, and then no edge counts as dead.
  for(int length : {200, 1200})
  {
    std::string ir = std::string(KNOWN_RECEIVER_IR) +
      "define available_externally void @helper(ptr %p, ptr %b) #3 {\n"
      "entry:\n"
      "  %c = icmp slt ptr %p, null\n"
      "  br i1 %c, label %b0, label %merge\n" +
      block_chain(length) +
      "  br label %merge\n"
      "merge:\n"
      "  %fn = phi ptr [ @one_target, %entry ], [ @two_target, %b" +
        std::to_string(length) + " ]\n"
      "  call void %fn(ptr %b, ptr %b) \"pony.noalloc\"\n"
      "  ret void\n"
      "}\n"
      "define internal void @caller(ptr %ctx) #1 {\n"
      "  %b = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
      "  call void @helper(ptr @one_inst, ptr %b)\n"
      "  ret void\n"
      "}\n";
    parse(ir.c_str());
    run_inline_held();
    EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
    EXPECT_EQ(length == 1200, has_call("caller", "helper"));
    EXPECT_EQ(length == 200, has_call("caller", "one_target"));
  }
}

TEST_F(NoAllocIRTest, ExtractFromInsertIntoConstant)
{
  // lib/llvm/patches/simplify-extractvalue-constant-base.diff
  parse(
    "@g = external global i8\n"
    "define void @f(ptr %b) {\n"
    "  %t = insertvalue {ptr, {ptr, i64}} { ptr @g, {ptr, i64} { ptr @g, "
      "i64 7 } }, ptr %b, 1, 0\n"
    "  %u = insertvalue {ptr, {ptr, i64}} %t, ptr %b, 0\n"
    "  ret void\n"
    "}\n");
  llvm::Function* f = module->getFunction("f");
  llvm::Instruction* tuple = &f->getEntryBlock().front();
  llvm::SimplifyQuery query(module->getDataLayout());

  EXPECT_EQ(module->getNamedValue("g"),
    llvm::simplifyExtractValueInst(tuple, {0}, query));
  EXPECT_EQ(f->getArg(0), llvm::simplifyExtractValueInst(tuple, {1, 0}, query));
  auto* last = llvm::dyn_cast_or_null<llvm::ConstantInt>(
    llvm::simplifyExtractValueInst(tuple, {1, 1}, query));
  ASSERT_NE(nullptr, last);
  EXPECT_EQ(7u, last->getZExtValue());
  EXPECT_EQ(nullptr, llvm::simplifyExtractValueInst(tuple, {1}, query));

  // Through both insertvalues.
  llvm::Value* outer = tuple->user_back();
  EXPECT_EQ(f->getArg(0), llvm::simplifyExtractValueInst(outer, {0}, query));
  EXPECT_EQ(f->getArg(0), llvm::simplifyExtractValueInst(outer, {1, 0}, query));
  EXPECT_EQ(last, llvm::simplifyExtractValueInst(outer, {1, 1}, query));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsInlineBudgetsAndRecheck)
{
  // 63 earlier inlines leave 1 inline in the 64-inline per-function budget, so
  // a 2-inline parameter-forwarded PONY_ATTR_TARGET_REACH_NOINLINE chain must
  // be re-checked and stay held.
  std::string budget_ir =
    "%Desc = type { ptr, ptr }\n"
    "%Obj = type { ptr }\n"
    "@clean_desc = available_externally constant %Desc "
      "{ ptr null, ptr @clean_target }\n"
    "@clean_inst = available_externally constant %Obj { ptr @clean_desc }\n"
    "@held_step_desc = available_externally constant %Desc "
      "{ ptr null, ptr @held_step }\n"
    "@held_step_inst = available_externally constant %Obj "
      "{ ptr @held_step_desc }\n"
    "@keep_budget = constant [1 x ptr] [ptr @budget_caller]\n"
    "define available_externally void @tiny_held() #2 { ret void }\n"
    "define available_externally void @clean_target(ptr %j, ptr %b) #1 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @held_step("
      "ptr %s, ptr %op, ptr %b) #2 {\n"
    "  %d = load ptr, ptr %op, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %op, ptr %b) \"pony.recorded_call\"=\"m_op\"\n"
    "  ret void\n"
    "}\n"
    "define void @two_step_start(ptr %s, ptr %op, ptr %b) #0 {\n"
    "  %d = load ptr, ptr %s, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %s, ptr %op, ptr %b) \"pony.recorded_call\"=\"m_s\"\n"
    "  ret void\n"
    "}\n"
    "define internal void @budget_caller(ptr %b) #4 {\n";
  for(int i = 0; i < 63; ++i)
    budget_ir += "  call void @tiny_held()\n";
  budget_ir +=
    "  call void @two_step_start(ptr @held_step_inst, ptr @clean_inst, "
      "ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { noinline noduplicate noipa \"pony.held_checked\"=\"\" "
      "\"pony.virtual_target\"=\"vt\" \"pony.generated\" }\n"
    "attributes #4 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #6 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n";
  parse(budget_ir.c_str());
  run_first_stage();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("budget_caller", "tiny_held"));
  EXPECT_TRUE(has_call("budget_caller", "two_step_start"));
  EXPECT_TRUE(kept("budget_caller", "two_step_start"));
  EXPECT_TRUE(has_tr_attr("budget_caller", "two_step_start"));

  // Diamond memoization budget boundary: 60 earlier inlines leave 4 inlines
  // (diamond_held_start + first diamond_held_mid + held_step + second
  // diamond_held_mid), so the memoized held_step inside the second
  // diamond_held_mid exceeds the 64-inline cap; 59 earlier inlines fit.
  std::string diamond_budget_ir =
    "%Desc = type { ptr, ptr }\n"
    "%Obj = type { ptr }\n"
    "@clean_desc = available_externally constant %Desc "
      "{ ptr null, ptr @clean_target }\n"
    "@clean_inst = available_externally constant %Obj { ptr @clean_desc }\n"
    "@held_step_desc = available_externally constant %Desc "
      "{ ptr null, ptr @held_step }\n"
    "@held_step_inst = available_externally constant %Obj "
      "{ ptr @held_step_desc }\n"
    "@keep_db = constant [2 x ptr] "
      "[ptr @diamond_budget_caller, ptr @diamond_budget_ok_caller]\n"
    "define available_externally void @tiny_held() #2 { ret void }\n"
    "define available_externally void @clean_target(ptr %j, ptr %b) #1 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @held_step("
      "ptr %s, ptr %op, ptr %b) #2 {\n"
    "  %d = load ptr, ptr %op, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %op, ptr %b) \"pony.recorded_call\"=\"m_op\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @diamond_held_mid(ptr %b) #2 {\n"
    "  %d = load ptr, ptr @held_step_inst, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr @held_step_inst, ptr @clean_inst, ptr %b) "
      "\"pony.recorded_call\"=\"m_s\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @diamond_held_start(ptr %b) #0 {\n"
    "  call void @diamond_held_mid(ptr %b)\n"
    "  call void @diamond_held_mid(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define internal void @diamond_budget_caller(ptr %b) #4 {\n";
  for(int i = 0; i < 60; ++i)
    diamond_budget_ir += "  call void @tiny_held()\n";
  diamond_budget_ir +=
    "  call void @diamond_held_start(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @diamond_budget_ok_caller(ptr %b) #4 {\n";
  for(int i = 0; i < 59; ++i)
    diamond_budget_ir += "  call void @tiny_held()\n";
  diamond_budget_ir +=
    "  call void @diamond_held_start(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { noinline noduplicate noipa \"pony.held_checked\"=\"\" "
      "\"pony.virtual_target\"=\"vt\" \"pony.generated\" }\n"
    "attributes #4 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #6 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n";
  parse(diamond_budget_ir.c_str());
  run_first_stage();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("diamond_budget_caller", "tiny_held"));
  EXPECT_TRUE(has_call("diamond_budget_caller", "diamond_held_start"));
  EXPECT_TRUE(kept("diamond_budget_caller", "diamond_held_start"));
  EXPECT_TRUE(has_tr_attr("diamond_budget_caller", "diamond_held_start"));
  EXPECT_FALSE(has_call("diamond_budget_ok_caller", "tiny_held"));
  EXPECT_FALSE(has_call("diamond_budget_ok_caller", "diamond_held_start"));

  // Releasing a target-reach call when an earlier inline reveals a local heap
  // allocation while exhausting the transitive parameter-forwarding budget.
  std::string upgrade_budget_ir =
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "%Desc = type { ptr, ptr }\n"
    "%Obj = type { ptr }\n"
    "@clean_desc = available_externally constant %Desc "
      "{ ptr null, ptr @clean_target }\n"
    "@clean_inst = available_externally constant %Obj { ptr @clean_desc }\n"
    "@held_step_desc = available_externally constant %Desc "
      "{ ptr null, ptr @held_step }\n"
    "@held_step_inst = available_externally constant %Obj "
      "{ ptr @held_step_desc }\n"
    "@keep_up = constant [1 x ptr] [ptr @upgrade_budget_caller]\n"
    "define available_externally void @tiny_held() #2 { ret void }\n"
    "define available_externally ptr @held_ret_alloc(ptr %ctx) #2 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  ret ptr %p\n"
    "}\n"
    "define available_externally void @clean_target(ptr %j, ptr %b) #1 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @held_step("
      "ptr %s, ptr %op, ptr %b) #2 {\n"
    "  %d = load ptr, ptr %op, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %op, ptr %b) \"pony.recorded_call\"=\"m_op\"\n"
    "  ret void\n"
    "}\n"
    "define void @two_step_up(ptr %s, ptr %op, ptr %p, ptr %b) #0 {\n"
    "  %d = load ptr, ptr %s, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %s, ptr %op, ptr %p) \"pony.recorded_call\"=\"m_s\"\n"
    "  ret void\n"
    "}\n"
    "define internal void @upgrade_budget_caller(ptr %ctx, ptr %b) #4 {\n";
  for(int i = 0; i < 62; ++i)
    upgrade_budget_ir += "  call void @tiny_held()\n";
  upgrade_budget_ir +=
    "  %p = call ptr @held_ret_alloc(ptr %ctx)\n"
    "  call void @two_step_up(ptr @held_step_inst, ptr @clean_inst, "
      "ptr %p, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { noinline noduplicate noipa \"pony.held_checked\"=\"\" "
      "\"pony.virtual_target\"=\"vt\" \"pony.generated\" }\n"
    "attributes #4 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #6 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n";
  parse(upgrade_budget_ir.c_str());
  run_first_stage();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("upgrade_budget_caller", "tiny_held"));
  EXPECT_FALSE(has_call("upgrade_budget_caller", "held_ret_alloc"));
  EXPECT_FALSE(has_call("upgrade_budget_caller", "two_step_up"));

  // A parameter-forwarded alloca-backed call that runs out of transitive inline
  // budget must still be reconsidered when a later held inline stores a local
  // heap allocation into that alloca.
  std::string recheck_noninv_ir =
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "%Desc = type { ptr, ptr }\n"
    "%Obj = type { ptr }\n"
    "@clean_desc = available_externally constant %Desc "
      "{ ptr null, ptr @clean_target }\n"
    "@clean_inst = available_externally constant %Obj { ptr @clean_desc }\n"
    "@held_s1_desc = available_externally constant %Desc "
      "{ ptr null, ptr @held_s1 }\n"
    "@held_s1_inst = available_externally constant %Obj { ptr @held_s1_desc }\n"
    "@held_s2_desc = available_externally constant %Desc "
      "{ ptr null, ptr @held_s2 }\n"
    "@held_s2_inst = available_externally constant %Obj { ptr @held_s2_desc }\n"
    "@keep_rn = constant [1 x ptr] [ptr @recheck_noninv_budget_caller]\n"
    "define available_externally void @tiny_held() #2 { ret void }\n"
    "define available_externally void @held_store_alloc("
      "ptr %ctx, ptr %slot) #2 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store ptr %p, ptr %slot, align 8\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @clean_target(ptr %j, ptr %b) #1 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @held_s2("
      "ptr %s2, ptr %op, ptr %b) #2 {\n"
    "  %d = load ptr, ptr %op, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %op, ptr %b) \"pony.recorded_call\"=\"m_op\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @held_s1("
      "ptr %s1, ptr %s2, ptr %op, ptr %b) #2 {\n"
    "  %d = load ptr, ptr %s2, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %s2, ptr %op, ptr %b) "
      "\"pony.recorded_call\"=\"m_s2\"\n"
    "  ret void\n"
    "}\n"
    "define void @three_step_up("
      "ptr %s1, ptr %s2, ptr %op, ptr %b) #0 {\n"
    "  %d = load ptr, ptr %s1, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %s1, ptr %s2, ptr %op, ptr %b) "
      "\"pony.recorded_call\"=\"m_s1\"\n"
    "  ret void\n"
    "}\n"
    "define internal void @recheck_noninv_budget_caller("
      "ptr %ctx, ptr %b) #4 {\n"
    "  %slot = alloca ptr, align 8\n"
    "  store ptr %b, ptr %slot, align 8\n";
  for(int i = 0; i < 62; ++i)
    recheck_noninv_ir += "  call void @tiny_held()\n";
  recheck_noninv_ir +=
    "  %p = load ptr, ptr %slot, align 8\n"
    "  call void @three_step_up(ptr @held_s1_inst, ptr @held_s2_inst, "
      "ptr @clean_inst, ptr %p) #6\n"
    "  call void @held_store_alloc(ptr %ctx, ptr %slot)\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { noinline noduplicate noipa \"pony.held_checked\"=\"\" "
      "\"pony.virtual_target\"=\"vt\" \"pony.generated\" }\n"
    "attributes #4 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #6 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n";
  parse(recheck_noninv_ir.c_str());
  run_first_stage();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("recheck_noninv_budget_caller", "tiny_held"));
  EXPECT_FALSE(has_call("recheck_noninv_budget_caller", "held_store_alloc"));
  EXPECT_FALSE(has_call("recheck_noninv_budget_caller", "three_step_up"));

  // Optional unmarked calls must not use up the inline limit before a later
  // held call near the 64-inline per-function cap.
  std::string strip_prio_ir =
    "%Desc = type { ptr, ptr }\n"
    "%Obj = type { ptr }\n"
    "@clean_desc = available_externally constant %Desc "
      "{ ptr null, ptr @clean_target }\n"
    "@clean_inst = available_externally constant %Obj { ptr @clean_desc }\n"
    "@held_step_desc = available_externally constant %Desc "
      "{ ptr null, ptr @held_step }\n"
    "@held_step_inst = available_externally constant %Obj "
      "{ ptr @held_step_desc }\n"
    "@keep_sp = constant [1 x ptr] [ptr @strip_priority_budget_caller]\n"
    "define available_externally void @tiny_held() #2 { ret void }\n"
    "define available_externally void @stale_plain_clean() #1 { ret void }\n"
    "define available_externally void @clean_target(ptr %j, ptr %b) #1 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @held_step("
      "ptr %s, ptr %op, ptr %b) #2 {\n"
    "  %d = load ptr, ptr %op, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %op, ptr %b) \"pony.recorded_call\"=\"m_op\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @strip_prio_start("
      "ptr %s, ptr %op, ptr %b) #0 {\n"
    "  call void @stale_plain_clean() #9\n"
    "  call void @stale_plain_clean() #9\n"
    "  %d = load ptr, ptr %s, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %s, ptr %op, ptr %b) \"pony.recorded_call\"=\"m_s\"\n"
    "  ret void\n"
    "}\n"
    "define internal void @strip_priority_budget_caller(ptr %b) #4 {\n";
  for(int i = 0; i < 61; ++i)
    strip_prio_ir += "  call void @tiny_held()\n";
  strip_prio_ir +=
    "  call void @strip_prio_start(ptr @held_step_inst, ptr @clean_inst, "
      "ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { noinline noduplicate noipa \"pony.held_checked\"=\"\" "
      "\"pony.virtual_target\"=\"vt\" \"pony.generated\" }\n"
    "attributes #4 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #6 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n"
    "attributes #9 = { noinline \"pony.target_reach_noinline\" }\n";
  parse(strip_prio_ir.c_str());
  run_first_stage();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("strip_priority_budget_caller", "tiny_held"));
  EXPECT_FALSE(has_call("strip_priority_budget_caller", "strip_prio_start"));
  EXPECT_FALSE(has_call("strip_priority_budget_caller", "held_step"));

  // A hop-capped (hop 4) PONY_ATTR_HELD_CHECKED callee still consumes inline
  // budget in InlineHeldCheckedTargets::run, so 59 prior inlines must hold a
  // 6-inline chain while 58 prior inlines fit.
  std::string hop_cap_budget_ir =
    "%Desc = type { ptr, ptr }\n"
    "%Obj = type { ptr }\n"
    "@clean_desc = available_externally constant %Desc "
      "{ ptr null, ptr @clean_target }\n"
    "@clean_inst = available_externally constant %Obj { ptr @clean_desc }\n"
    "@held_step_desc = available_externally constant %Desc "
      "{ ptr null, ptr @held_step }\n"
    "@held_step_inst = available_externally constant %Obj "
      "{ ptr @held_step_desc }\n"
    "@hc4_desc = available_externally constant %Desc { ptr null, ptr @hc4 }\n"
    "@hc4_inst = available_externally constant %Obj { ptr @hc4_desc }\n"
    "@hc3_desc = available_externally constant %Desc { ptr null, ptr @hc3 }\n"
    "@hc3_inst = available_externally constant %Obj { ptr @hc3_desc }\n"
    "@hc2_desc = available_externally constant %Desc { ptr null, ptr @hc2 }\n"
    "@hc2_inst = available_externally constant %Obj { ptr @hc2_desc }\n"
    "@hc1_desc = available_externally constant %Desc { ptr null, ptr @hc1 }\n"
    "@hc1_inst = available_externally constant %Obj { ptr @hc1_desc }\n"
    "@keep_hc = constant [2 x ptr] "
      "[ptr @hop_cap_held_budget_hold, ptr @hop_cap_held_budget_ok]\n"
    "define available_externally void @tiny_held() #2 { ret void }\n"
    "define available_externally void @clean_target(ptr %j, ptr %b) #1 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @held_step("
      "ptr %s, ptr %op, ptr %b) #2 {\n"
    "  %d = load ptr, ptr %op, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %op, ptr %b) \"pony.recorded_call\"=\"m_op\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @hc4(ptr %s, ptr %b) #2 { ret void }\n"
    "define available_externally void @hc3(ptr %s, ptr %b) #2 {\n"
    "  %d = load ptr, ptr @hc4_inst, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr @hc4_inst, ptr %b) \"pony.recorded_call\"=\"m_h\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @hc2(ptr %s, ptr %b) #2 {\n"
    "  %d = load ptr, ptr @hc3_inst, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr @hc3_inst, ptr %b) \"pony.recorded_call\"=\"m_h\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @hc1(ptr %s, ptr %b) #2 {\n"
    "  %d = load ptr, ptr @hc2_inst, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr @hc2_inst, ptr %b) \"pony.recorded_call\"=\"m_h\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @hc_start(ptr %j, ptr %b) #0 {\n"
    "  %d = load ptr, ptr %j, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_h\"\n"
    "  call void @held_step(ptr @held_step_inst, ptr @clean_inst, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define internal void @hop_cap_held_budget_hold(ptr %b) #4 {\n";
  for(int i = 0; i < 59; ++i)
    hop_cap_budget_ir += "  call void @tiny_held()\n";
  hop_cap_budget_ir +=
    "  call void @hc_start(ptr @hc1_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @hop_cap_held_budget_ok(ptr %b) #4 {\n";
  for(int i = 0; i < 58; ++i)
    hop_cap_budget_ir += "  call void @tiny_held()\n";
  hop_cap_budget_ir +=
    "  call void @hc_start(ptr @hc1_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { noinline noduplicate noipa \"pony.held_checked\"=\"\" "
      "\"pony.virtual_target\"=\"vt\" \"pony.generated\" }\n"
    "attributes #4 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #6 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n";
  parse(hop_cap_budget_ir.c_str());
  run_first_stage();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("hop_cap_held_budget_hold", "tiny_held"));
  EXPECT_TRUE(has_call("hop_cap_held_budget_hold", "hc_start"));
  EXPECT_TRUE(kept("hop_cap_held_budget_hold", "hc_start"));
  EXPECT_TRUE(has_tr_attr("hop_cap_held_budget_hold", "hc_start"));
  EXPECT_FALSE(has_call("hop_cap_held_budget_ok", "tiny_held"));
  EXPECT_FALSE(has_call("hop_cap_held_budget_ok", "hc_start"));
  EXPECT_FALSE(has_call("hop_cap_held_budget_ok", "held_step"));

  // Instruction-count caps: single callee > MAX_INLINE_CALLEE_INSTS (2000),
  // ArgReleased recheck on MAX_INLINED_INSTS_PER_FN (8000) with inlines < 64,
  // and diamond VerifiedState::insts_used boundary.
  auto make_adds = [](unsigned count)
  {
    std::string body;
    for(unsigned i = 0; i < count; ++i)
      body += "  %v" + std::to_string(i) + " = add i64 1, 2\n";
    return body;
  };
  std::string inst_budget_ir =
    "%Desc = type { ptr, ptr }\n"
    "%Obj = type { ptr }\n"
    "@clean_desc = available_externally constant %Desc "
      "{ ptr null, ptr @clean_target }\n"
    "@clean_inst = available_externally constant %Obj { ptr @clean_desc }\n"
    "@med_held_desc = available_externally constant %Desc "
      "{ ptr null, ptr @med_held }\n"
    "@med_held_inst = available_externally constant %Obj "
      "{ ptr @med_held_desc }\n"
    "@keep_ib = constant [5 x ptr] "
      "[ptr @inst_cap_single_callee, ptr @inst_cap_recheck_hold, "
      " ptr @inst_cap_recheck_ok, ptr @inst_diamond_hold, "
      " ptr @inst_diamond_ok]\n"
    "define available_externally void @clean_target(ptr %j, ptr %b) #1 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @big_held() #2 {\n" +
    make_adds(1900) +
    "  ret void\n"
    "}\n"
    "define available_externally void @huge_callee(ptr %j, ptr %b) #0 {\n" +
    make_adds(2001) +
    "  %d = load ptr, ptr %j, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @med_held("
      "ptr %s, ptr %op, ptr %b) #2 {\n" +
    make_adds(205) +
    "  %d = load ptr, ptr %op, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %op, ptr %b) \"pony.recorded_call\"=\"m_op\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @med_start("
      "ptr %s, ptr %op, ptr %b) #0 {\n" +
    make_adds(205) +
    "  %d = load ptr, ptr %s, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %s, ptr %op, ptr %b) \"pony.recorded_call\"=\"m_s\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @dia_inst_mid(ptr %b) #2 {\n" +
    make_adds(20) +
    "  %d = load ptr, ptr @med_held_inst, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr @med_held_inst, ptr @clean_inst, ptr %b) "
      "\"pony.recorded_call\"=\"m_s\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @dia_inst_start(ptr %b) #0 {\n"
    "  call void @dia_inst_mid(ptr %b)\n"
    "  call void @dia_inst_mid(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define internal void @inst_cap_single_callee(ptr %b) #4 {\n"
    "  call void @huge_callee(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @inst_cap_recheck_hold(ptr %b) #4 {\n"
    "  call void @big_held()\n"
    "  call void @big_held()\n"
    "  call void @big_held()\n"
    "  call void @big_held()\n"
    "  call void @med_start(ptr @med_held_inst, ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @inst_cap_recheck_ok(ptr %b) #4 {\n"
    "  call void @big_held()\n"
    "  call void @big_held()\n"
    "  call void @big_held()\n"
    "  call void @med_start(ptr @med_held_inst, ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @inst_diamond_hold(ptr %b) #4 {\n"
    "  call void @big_held()\n"
    "  call void @big_held()\n"
    "  call void @big_held()\n"
    "  call void @big_held()\n"
    "  call void @dia_inst_start(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @inst_diamond_ok(ptr %b) #4 {\n"
    "  call void @big_held()\n"
    "  call void @big_held()\n"
    "  call void @big_held()\n"
    "  call void @dia_inst_start(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { noinline noduplicate noipa \"pony.held_checked\"=\"\" "
      "\"pony.virtual_target\"=\"vt\" \"pony.generated\" }\n"
    "attributes #4 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #6 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n";
  parse(inst_budget_ir.c_str());
  run_first_stage();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(has_call("inst_cap_single_callee", "huge_callee"));
  EXPECT_TRUE(kept("inst_cap_single_callee", "huge_callee"));
  EXPECT_TRUE(has_tr_attr("inst_cap_single_callee", "huge_callee"));
  EXPECT_FALSE(has_call("inst_cap_recheck_hold", "big_held"));
  EXPECT_TRUE(has_call("inst_cap_recheck_hold", "med_start"));
  EXPECT_TRUE(kept("inst_cap_recheck_hold", "med_start"));
  EXPECT_TRUE(has_tr_attr("inst_cap_recheck_hold", "med_start"));
  EXPECT_FALSE(has_call("inst_cap_recheck_ok", "big_held"));
  EXPECT_FALSE(has_call("inst_cap_recheck_ok", "med_start"));
  EXPECT_FALSE(has_call("inst_cap_recheck_ok", "med_held"));
  EXPECT_FALSE(has_call("inst_diamond_hold", "big_held"));
  EXPECT_TRUE(has_call("inst_diamond_hold", "dia_inst_start"));
  EXPECT_TRUE(kept("inst_diamond_hold", "dia_inst_start"));
  EXPECT_TRUE(has_tr_attr("inst_diamond_hold", "dia_inst_start"));
  EXPECT_FALSE(has_call("inst_diamond_ok", "big_held"));
  EXPECT_FALSE(has_call("inst_diamond_ok", "dia_inst_start"));

  // Exposed is_held calls must run before newly-spliced after_recorded
  // ArgReleased calls so unbudgeted ArgReleased calls cannot starve them
  // under either MAX_INLINES_PER_FN (64) or MAX_INLINED_INSTS_PER_FN (8000).
  std::string arg_prio_ir =
    "%Desc = type { ptr, ptr }\n"
    "%Obj = type { ptr }\n"
    "@clean_desc = available_externally constant %Desc "
      "{ ptr null, ptr @clean_target }\n"
    "@clean_inst = available_externally constant %Obj { ptr @clean_desc }\n"
    "@op1_desc = available_externally constant %Desc "
      "{ ptr null, ptr @op1_held }\n"
    "@op1_inst = available_externally constant %Obj { ptr @op1_desc }\n"
    "@op2_desc = available_externally constant %Desc "
      "{ ptr null, ptr @op2_held }\n"
    "@op2_inst = available_externally constant %Obj { ptr @op2_desc }\n"
    "@op1_big_desc = available_externally constant %Desc "
      "{ ptr null, ptr @op1_held_big }\n"
    "@op1_big_inst = available_externally constant %Obj { ptr @op1_big_desc }\n"
    "@op2_big_desc = available_externally constant %Desc "
      "{ ptr null, ptr @op2_held_big }\n"
    "@op2_big_inst = available_externally constant %Obj { ptr @op2_big_desc }\n"
    "@keep_ap = constant [2 x ptr] "
      "[ptr @arg_priority_inlines_cap, ptr @arg_priority_insts_cap]\n"
    "define available_externally void @tiny_held() #2 { ret void }\n"
    "define available_externally void @big_held() #2 {\n" +
    make_adds(1900) +
    "  ret void\n"
    "}\n"
    "define available_externally void @clean_target(ptr %j, ptr %b) #1 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @clean_tr(ptr %j, ptr %b) #0 {\n"
    "  %d = load ptr, ptr %j, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @clean_tr_big(ptr %j, ptr %b) #0 {\n" +
    make_adds(200) +
    "  %d = load ptr, ptr %j, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @op1_held("
      "ptr %s, ptr %j, ptr %b) #2 {\n"
    "  call void @clean_tr(ptr %j, ptr %b) #6\n"
    "  call void @clean_tr(ptr %j, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @op2_held("
      "ptr %s, ptr %op3, ptr %b) #2 {\n"
    "  %d = load ptr, ptr %op3, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %op3, ptr %b) \"pony.recorded_call\"=\"m_op3\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @op1_held_big("
      "ptr %s, ptr %j, ptr %b) #2 {\n"
    "  call void @clean_tr_big(ptr %j, ptr %b) #6\n"
    "  call void @clean_tr_big(ptr %j, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @op2_held_big("
      "ptr %s, ptr %op3, ptr %b) #2 {\n" +
    make_adds(100) +
    "  %d = load ptr, ptr %op3, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %op3, ptr %b) \"pony.recorded_call\"=\"m_op3\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @arg_prio_root("
      "ptr %op1, ptr %op2, ptr %op3, ptr %b) #0 {\n"
    "  %d1 = load ptr, ptr %op1, align 8\n"
    "  %s1 = getelementptr inbounds i8, ptr %d1, i64 8\n"
    "  %f1 = load ptr, ptr %s1, align 8\n"
    "  call void %f1(ptr %op1, ptr %op3, ptr %b) "
      "\"pony.recorded_call\"=\"m_op1\"\n"
    "  %d2 = load ptr, ptr %op2, align 8\n"
    "  %s2 = getelementptr inbounds i8, ptr %d2, i64 8\n"
    "  %f2 = load ptr, ptr %s2, align 8\n"
    "  call void %f2(ptr %op2, ptr %op3, ptr %b) "
      "\"pony.recorded_call\"=\"m_op2\"\n"
    "  ret void\n"
    "}\n"
    "define internal void @arg_priority_inlines_cap(ptr %b) #4 {\n";
  for(int i = 0; i < 60; ++i)
    arg_prio_ir += "  call void @tiny_held()\n";
  arg_prio_ir +=
    "  call void @arg_prio_root(ptr @op1_inst, ptr @op2_inst, "
      "ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @arg_priority_insts_cap(ptr %b) #4 {\n"
    "  call void @big_held()\n"
    "  call void @big_held()\n"
    "  call void @big_held()\n"
    "  call void @big_held()\n"
    "  call void @arg_prio_root(ptr @op1_big_inst, ptr @op2_big_inst, "
      "ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { noinline noduplicate noipa \"pony.held_checked\"=\"\" "
      "\"pony.virtual_target\"=\"vt\" \"pony.generated\" }\n"
    "attributes #4 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #6 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n";
  parse(arg_prio_ir.c_str());
  run_first_stage();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("arg_priority_inlines_cap", "tiny_held"));
  EXPECT_FALSE(has_call("arg_priority_inlines_cap", "arg_prio_root"));
  EXPECT_FALSE(has_call("arg_priority_inlines_cap", "op1_held"));
  EXPECT_FALSE(has_call("arg_priority_inlines_cap", "op2_held"));
  EXPECT_TRUE(has_call("arg_priority_inlines_cap", "clean_tr"));
  EXPECT_TRUE(kept("arg_priority_inlines_cap", "clean_tr"));
  EXPECT_FALSE(has_call("arg_priority_insts_cap", "big_held"));
  EXPECT_FALSE(has_call("arg_priority_insts_cap", "arg_prio_root"));
  EXPECT_FALSE(has_call("arg_priority_insts_cap", "op1_held_big"));
  EXPECT_FALSE(has_call("arg_priority_insts_cap", "op2_held_big"));
  EXPECT_TRUE(has_call("arg_priority_insts_cap", "clean_tr_big"));
  EXPECT_TRUE(kept("arg_priority_insts_cap", "clean_tr_big"));
}

TEST_P(HeldCheckedTargetsCallerTest, EdgeCasesAndInlinedAllocGuards)
{
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "declare void @unknown_c_fn()\n"
    "declare i32 @__gxx_personality_v0(...)\n"
    "%Desc = type { ptr, ptr }\n"
    "%Obj = type { ptr }\n"
    "@llvm.compiler.used = appending global [1 x ptr] "
      "[ptr @det_ind_vt.copy], section \"llvm.metadata\"\n"
    "@clean_desc = available_externally constant %Desc "
      "{ ptr null, ptr @clean_target }\n"
    "@clean_inst = available_externally constant %Obj { ptr @clean_desc }\n"
    "@pair_objs_edge = available_externally constant [2 x %Obj] "
      "[%Obj { ptr @clean_desc }, %Obj { ptr @clean_desc }]\n"
    "@held_step_desc = available_externally constant %Desc "
      "{ ptr null, ptr @held_step }\n"
    "@held_step_inst = available_externally constant %Obj "
      "{ ptr @held_step_desc }\n"
    "@two_step_desc = available_externally constant %Desc "
      "{ ptr null, ptr @two_step_start }\n"
    "@two_step_inst = available_externally constant %Obj "
      "{ ptr @two_step_desc }\n"
    "@def_ni_na_desc = available_externally constant %Desc "
      "{ ptr null, ptr @def_ni_na_target }\n"
    "@def_ni_na_inst = available_externally constant %Obj "
      "{ ptr @def_ni_na_desc }\n"
    "@def_na_clean_desc = available_externally constant %Desc "
      "{ ptr null, ptr @def_na_clean_target }\n"
    "@def_na_clean_inst = available_externally constant %Obj "
      "{ ptr @def_na_clean_desc }\n"
    "@def_na_dirty_desc = available_externally constant %Desc "
      "{ ptr null, ptr @def_na_dirty_target }\n"
    "@def_na_dirty_inst = available_externally constant %Obj "
      "{ ptr @def_na_dirty_desc }\n"
    "@decl_na_desc = available_externally constant %Desc "
      "{ ptr null, ptr @decl_na_plain }\n"
    "@decl_na_inst = available_externally constant %Obj "
      "{ ptr @decl_na_desc }\n"
    "@after_rec_dyn_desc = available_externally constant %Desc "
      "{ ptr null, ptr @after_rec_noalloc_dyn }\n"
    "@after_rec_dyn_inst = available_externally constant %Obj "
      "{ ptr @after_rec_dyn_desc }\n"
    "@after_rec_mixed_tr_desc = available_externally constant %Desc "
      "{ ptr null, ptr @after_rec_mixed_tr }\n"
    "@after_rec_mixed_tr_inst = available_externally constant %Obj "
      "{ ptr @after_rec_mixed_tr_desc }\n"
    "@avail_ni_vt_desc = available_externally constant %Desc "
      "{ ptr null, ptr @avail_ni_vt }\n"
    "@avail_ni_vt_inst = available_externally constant %Obj "
      "{ ptr @avail_ni_vt_desc }\n"
    "@hop_mixed_leaf_desc = available_externally constant %Desc "
      "{ ptr null, ptr @hop_mixed_leaf }\n"
    "@hop_mixed_leaf_inst = available_externally constant %Obj "
      "{ ptr @hop_mixed_leaf_desc }\n"
    "@tuple_job_a_desc = available_externally constant %Desc "
      "{ ptr null, ptr @tuple_job_a }\n"
    "@tuple_job_a_inst = available_externally constant %Obj "
      "{ ptr @tuple_job_a_desc }\n"
    "@after_rec_ind_decl_desc = available_externally constant %Desc "
      "{ ptr null, ptr @after_rec_ind_decl }\n"
    "@after_rec_ind_decl_inst = available_externally constant %Obj "
      "{ ptr @after_rec_ind_decl_desc }\n"
    "@after_rec_ind_dyn_desc = available_externally constant %Desc "
      "{ ptr null, ptr @after_rec_ind_dyn }\n"
    "@after_rec_ind_dyn_inst = available_externally constant %Obj "
      "{ ptr @after_rec_ind_dyn_desc }\n"
    "@after_rec_nonmono_desc = available_externally constant %Desc "
      "{ ptr null, ptr @after_rec_nonmono }\n"
    "@after_rec_nonmono_inst = available_externally constant %Obj "
      "{ ptr @after_rec_nonmono_desc }\n"
    "@hop_tr1_desc = available_externally constant %Desc "
      "{ ptr null, ptr @hop_tr_step1 }\n"
    "@hop_tr1_inst = available_externally constant %Obj "
      "{ ptr @hop_tr1_desc }\n"
    "@hop_tr2_desc = available_externally constant %Desc "
      "{ ptr null, ptr @hop_tr_step2 }\n"
    "@hop_tr2_inst = available_externally constant %Obj "
      "{ ptr @hop_tr2_desc }\n"
    "@hop_tr3_desc = available_externally constant %Desc "
      "{ ptr null, ptr @hop_tr_step3 }\n"
    "@hop_tr3_inst = available_externally constant %Obj "
      "{ ptr @hop_tr3_desc }\n"
    "@hop_tr4_desc = available_externally constant %Desc "
      "{ ptr null, ptr @hop_tr_step4 }\n"
    "@hop_tr4_inst = available_externally constant %Obj "
      "{ ptr @hop_tr4_desc }\n"
    "@hop_tr_leaf_desc = available_externally constant %Desc "
      "{ ptr null, ptr @hop_tr_leaf }\n"
    "@hop_tr_leaf_inst = available_externally constant %Obj "
      "{ ptr @hop_tr_leaf_desc }\n"
    "@hop_sh4_desc = available_externally constant %Desc "
      "{ ptr null, ptr @hop_sh4 }\n"
    "@hop_sh4_inst = available_externally constant %Obj "
      "{ ptr @hop_sh4_desc }\n"
    "@shared_hop_desc = available_externally constant %Desc "
      "{ ptr null, ptr @shared_hop_check }\n"
    "@shared_hop_inst = available_externally constant %Obj "
      "{ ptr @shared_hop_desc }\n"
    "@held_ind_bad_desc = available_externally constant %Desc "
      "{ ptr null, ptr @held_ind_bad }\n"
    "@held_ind_bad_inst = available_externally constant %Obj "
      "{ ptr @held_ind_bad_desc }\n"
    "@hop_sh3_desc = available_externally constant %Desc "
      "{ ptr null, ptr @hop_sh3 }\n"
    "@hop_sh3_inst = available_externally constant %Obj "
      "{ ptr @hop_sh3_desc }\n"
    "@hop_sh2_desc = available_externally constant %Desc "
      "{ ptr null, ptr @hop_sh2 }\n"
    "@hop_sh2_inst = available_externally constant %Obj "
      "{ ptr @hop_sh2_desc }\n"
    "@g_hop5_desc = available_externally constant %Desc "
      "{ ptr null, ptr @g_hop5 }\n"
    "@g_hop5_inst = available_externally constant %Obj { ptr @g_hop5_desc }\n"
    "@g_hop4_desc = available_externally constant %Desc "
      "{ ptr null, ptr @g_hop4 }\n"
    "@g_hop4_inst = available_externally constant %Obj { ptr @g_hop4_desc }\n"
    "@g_hop3_desc = available_externally constant %Desc "
      "{ ptr null, ptr @g_hop3 }\n"
    "@g_hop3_inst = available_externally constant %Obj { ptr @g_hop3_desc }\n"
    "@g_hop2_desc = available_externally constant %Desc "
      "{ ptr null, ptr @g_hop2 }\n"
    "@g_hop2_inst = available_externally constant %Obj { ptr @g_hop2_desc }\n"
    "@g_hop1_desc = available_externally constant %Desc "
      "{ ptr null, ptr @g_hop1 }\n"
    "@g_hop1_inst = available_externally constant %Obj { ptr @g_hop1_desc }\n"
    "@g_hop4_lit_na_desc = available_externally constant %Desc "
      "{ ptr null, ptr @g_hop4_lit_na }\n"
    "@g_hop4_lit_na_inst = available_externally constant %Obj "
      "{ ptr @g_hop4_lit_na_desc }\n"
    "@g_hop3_lit_desc = available_externally constant %Desc "
      "{ ptr null, ptr @g_hop3_lit }\n"
    "@g_hop3_lit_inst = available_externally constant %Obj "
      "{ ptr @g_hop3_lit_desc }\n"
    "@g_hop2_lit_desc = available_externally constant %Desc "
      "{ ptr null, ptr @g_hop2_lit }\n"
    "@g_hop2_lit_inst = available_externally constant %Obj "
      "{ ptr @g_hop2_lit_desc }\n"
    "@g_hop1_lit_desc = available_externally constant %Desc "
      "{ ptr null, ptr @g_hop1_lit }\n"
    "@g_hop1_lit_inst = available_externally constant %Obj "
      "{ ptr @g_hop1_lit_desc }\n"
    "@plain_canrun_desc = available_externally constant %Desc "
      "{ ptr null, ptr @after_rec_plain_canrun }\n"
    "@plain_canrun_inst = available_externally constant %Obj "
      "{ ptr @plain_canrun_desc }\n"
    "@after_rec_bare_ind_desc = available_externally constant %Desc "
      "{ ptr null, ptr @after_rec_bare_ind }\n"
    "@after_rec_bare_ind_inst = available_externally constant %Obj "
      "{ ptr @after_rec_bare_ind_desc }\n"
    "@after_rec_lit_cyc_desc = available_externally constant %Desc "
      "{ ptr null, ptr @after_rec_lit_cyc }\n"
    "@after_rec_lit_cyc_inst = available_externally constant %Obj "
      "{ ptr @after_rec_lit_cyc_desc }\n"
    "@keep_edges = constant [93 x ptr] "
      "[ptr @pos_direct_recorded_held, ptr @pos_direct_held_call, "
      " ptr @neg_nested_held_inline_bad, ptr @pos_mixed_rec_tr_held, "
      " ptr @pos_mixed_rec_tr_noalloc, ptr @neg_mixed_rec_tr_noalloc_dyn, "
      " ptr @neg_mixed_rec_tr_noalloc_decl, ptr @pos_mixed_rec_tr_after_rec, "
      " ptr @neg_mixed_rec_tr_hop_limit, ptr @pos_def_ni_na_target, "
      " ptr @pos_rec_def_na_clean, ptr @neg_rec_def_na_dirty, "
      " ptr @pos_plain_call_noinline_na, ptr @neg_plain_call_noinline_held, "
      " ptr @pos_ind_tr_det_copy, ptr @neg_ind_tr_det_missing, "
      " ptr @pos_ind_tr_held_prop, ptr @pos_stale_scalar_inline, "
      " ptr @pos_rec_held_does_not_starve, ptr @neg_rec_held_const_dep, "
      " ptr @neg_preexisting_history_cycle, ptr @neg_avail_ni_no_copy, "
      " ptr @neg_direct_avail_ni_no_copy, ptr @neg_strip_alloc_callee, "
      " ptr @neg_strip_c_ffi_callee, ptr @neg_strip_bare_ind_callee, "
      " ptr @neg_after_rec_noalloc_dyn, "
      " ptr @neg_unmarked_can_run_noalloc_dyn, "
      " ptr @pos_unmarked_can_run_noalloc_const, "
      " ptr @neg_unmarked_can_run_noalloc_prop, "
      " ptr @pos_unmarked_ind_unbox_wrapper, "
      " ptr @neg_unmarked_ind_unbox_dirty, "
      " ptr @neg_unmarked_ind_decl_before, "
      " ptr @pos_unmarked_ind_decl_after, "
      " ptr @neg_unmarked_ind_dyn_after, ptr @neg_after_rec_const_nonmono, "
      " ptr @neg_verified_hops_nonmono, "
      " ptr @neg_rec_tr_cycle, ptr @neg_five_hop_global_rec, "
      " ptr @pos_strip_ret_ptr, ptr @pos_skipped_after_held_inline, "
      " ptr @pos_alloca_invariant_after_held_inline, "
      " ptr @pos_gep_index_after_held_inline, "
      " ptr @neg_verified_after_rec_reuse, ptr @pos_tuple_insert_i64, "
      " ptr @pos_two_hop_tuple_bottom_up, ptr @neg_freeze_partial_tuple, "
      " ptr @pos_nested_tuple_multi_extract, "
      " ptr @pos_indirect_tr_three_hop, "
      " ptr @neg_indirect_tr_hop_limit, "
      " ptr @neg_same_fn_tr_history, "
      " ptr @neg_strip_virtual_ind_callee, "
      " ptr @pos_root_hist_cycle_strip, "
      " ptr @neg_inner_callsite_history, "
      " ptr @neg_intermediate_callsite_history, "
      " ptr @neg_verified_history_reuse, "
      " ptr @neg_four_hop_literal_noalloc_fifth_hop, "
      " ptr @pos_ind_tr_noalloc_missing, "
      " ptr @pos_ind_tr_noalloc_avail_ni, "
      " ptr @pos_direct_noalloc_decl_clean, "
      " ptr @pos_direct_noalloc_avail_ni_clean, "
      " ptr @neg_plain_helper_const_can_run_noalloc, "
      " ptr @neg_after_rec_bare_ind, "
      " ptr @neg_inlined_alloc_nested_tr, "
      " ptr @neg_inlined_helper_alloc_nested_tr, "
      " ptr @neg_strip_unmarked_asm, "
      " ptr @pos_strip_noalloc_asm, "
      " ptr @pos_strip_borrow_asm, "
      " ptr @neg_inlined_held_alloc_nested_tr, "
      " ptr @neg_inlined_noalloc_alloc_nested_tr, "
      " ptr @neg_inlined_alloc_rec_tr, "
      " ptr @neg_inlined_alloc_decl_tr, "
      " ptr @neg_inlined_alloc_ind_na_tr, "
      " ptr @pos_no_alloc_ind_na_tr, "
      " ptr @neg_after_rec_bare_ind_tr, "
      " ptr @pos_noninlined_alloc_nested_tr, "
      " ptr @neg_verified_cache_inlined_alloc_tr, "
      " ptr @pos_phi_origin_after_invoke_inline, "
      " ptr @neg_freeze_poison_gep_const, "
      " ptr @neg_noninlined_helper_held_prop, "
      " ptr @neg_noninlined_helper_tr_req, "
      " ptr @neg_verified_cache_inlined_sep, "
      " ptr @neg_decl_non_noalloc_tr_before, "
      " ptr @neg_inlined_alloc_decl_non_noalloc_tr, "
      " ptr @pos_const_struct_tuple_devirt, "
      " ptr @pos_non_rpo_callee_devirt, "
      " ptr @neg_after_rec_lit_const_cycle, "
      " ptr @pos_strip_direct_rec_noalloc, "
      " ptr @neg_strip_direct_rec_noalloc_dirty, "
      " ptr @neg_verified_depth_guard, "
      " ptr @smoke_fn_attrs_change, "
      " ptr @neg_inline_fail_arg_restore, "
      " ptr @pos_inline_fail_strip_keep]\n"
    "declare void @decl_na_plain(ptr, ptr) #0\n"
    "declare void @det_ind_vt(ptr, ptr) #1\n"
    "declare void @det_ind_missing(ptr, ptr) #1\n"
    "define internal void @det_ind_vt.copy(ptr %j, ptr %b) #4 "
      "!pony.noalloc.checked_copy !0 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @clean_target(ptr %j, ptr %b) #1 {\n"
    "  ret void\n"
    "}\n"
    "define void @def_ni_na_target(ptr %j, ptr %b) #10 {\n"
    "  call void %b() \"pony.recorded_call\"=\"m_dyn\"\n"
    "  ret void\n"
    "}\n"
    "define void @def_na_clean_target(ptr %j, ptr %b) #0 {\n"
    "  call void @clean_target(ptr @clean_inst, ptr %b) "
      "\"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define void @def_na_dirty_target(ptr %j, ptr %b) #0 {\n"
    "  call void %b() \"pony.recorded_call\"=\"m_dyn\"\n"
    "  ret void\n"
    "}\n"
    "define void @det_start(ptr %j, ptr %b) #0 {\n"
    "  %d = load ptr, ptr %j, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_job\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @held_step("
      "ptr %s, ptr %op, ptr %b) #2 {\n"
    "  %d = load ptr, ptr %op, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %op, ptr %b) \"pony.recorded_call\"=\"m_op\"\n"
    "  ret void\n"
    "}\n"
    "define void @two_step_start(ptr %s, ptr %op, ptr %b) #0 {\n"
    "  %d = load ptr, ptr %s, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %s, ptr %op, ptr %b) \"pony.recorded_call\"=\"m_s\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @direct_rec_held_start("
      "ptr %op, ptr %b) #0 {\n"
    "  call void @held_step(ptr @held_step_inst, ptr %op, ptr %b) "
      "\"pony.recorded_call\"=\"m_s\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @direct_held_start("
      "ptr %op, ptr %b) #0 {\n"
    "  call void @held_step(ptr @held_step_inst, ptr %op, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @plain_ni_na_start(ptr %b) #0 {\n"
    "  call void @def_na_dirty_target(ptr @clean_inst, ptr %b) #15\n"
    "  call void @clean_target(ptr @clean_inst, ptr %b) "
      "\"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define void @plain_ni_held_start(ptr %op, ptr %b) #0 {\n"
    "  call void @held_step(ptr @held_step_inst, ptr %op, ptr %b) #15\n"
    "  ret void\n"
    "}\n"
    "define void @bad_held_inline(ptr %b) #11 {\n"
    "  call void %b() \"pony.recorded_call\"=\"m_dyn\"\n"
    "  ret void\n"
    "}\n"
    "define void @nested_held_inline_start(ptr %b) #0 {\n"
    "  call void @bad_held_inline(ptr %b)\n"
    "  call void @clean_target(ptr @clean_inst, ptr %b) "
      "\"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define void @mixed_rec_tr_start(ptr %m, ptr %s, ptr %op, ptr %b) #0 {\n"
    "  %d = load ptr, ptr %m, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %s, ptr %op, ptr %b) #13\n"
    "  ret void\n"
    "}\n"
    "define void @mixed_rec_tr_2arg(ptr %m, ptr %j, ptr %b) #0 {\n"
    "  %d = load ptr, ptr %m, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) #13\n"
    "  ret void\n"
    "}\n"
    "define void @ind_tr_stale_2arg(ptr %fn, ptr %j, ptr %b) #0 {\n"
    "  call void %fn(ptr %j, ptr %b) #12\n"
    "  ret void\n"
    "}\n"
    "define void @ind_tr_non_na_2arg(ptr %fn, ptr %j, ptr %b) #0 {\n"
    "  call void %fn(ptr %j, ptr %b) #17\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @direct_noalloc_decl_start("
      "ptr %b) #0 {\n"
    "  call void @det_ind_missing(ptr @clean_inst, ptr %b) \"pony.noalloc\"\n"
    "  call void @clean_target(ptr @clean_inst, ptr %b) "
      "\"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @direct_noalloc_avail_ni_start("
      "ptr %b) #0 {\n"
    "  call void @avail_ni_vt(ptr @clean_inst, ptr %b) \"pony.noalloc\"\n"
    "  call void @clean_target(ptr @clean_inst, ptr %b) "
      "\"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @inner_hist_start("
      "ptr %op, ptr %b) #0 {\n"
    "  call void @held_step(ptr @held_step_inst, ptr %op, ptr %b) "
      "\"pony.recorded_call\"=\"m_s\", !inline_history !2\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @inter_hist_b(ptr %op, ptr %b) #0 {\n"
    "  call void @held_step(ptr @held_step_inst, ptr %op, ptr %b) "
      "\"pony.recorded_call\"=\"m_s\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @inter_hist_a(ptr %op, ptr %b) #0 {\n"
    "  call void @inter_hist_b(ptr %op, ptr %b) #6, !inline_history !2\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @ver_hist_start(ptr %b) #0 {\n"
    "  call void @inter_hist_b(ptr @clean_inst, ptr %b) #6\n"
    "  call void @inter_hist_b(ptr @clean_inst, ptr %b) #6, "
      "!inline_history !2\n"
    "  ret void\n"
    "}\n"
    "define void @g_hop4_lit_na(ptr %j, ptr %b) #1 {\n"
    "  call void @det_start(ptr @clean_inst, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @g_hop3_lit(ptr %j, ptr %b) #0 {\n"
    "  %d = load ptr, ptr @g_hop4_lit_na_inst, align 8\n"
    "  %s = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %f = load ptr, ptr %s, align 8\n"
    "  call void %f(ptr @g_hop4_lit_na_inst, ptr %b) "
      "\"pony.recorded_call\"=\"m_h\"\n"
    "  ret void\n"
    "}\n"
    "define void @g_hop2_lit(ptr %j, ptr %b) #0 {\n"
    "  %d = load ptr, ptr @g_hop3_lit_inst, align 8\n"
    "  %s = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %f = load ptr, ptr %s, align 8\n"
    "  call void %f(ptr @g_hop3_lit_inst, ptr %b) "
      "\"pony.recorded_call\"=\"m_h\"\n"
    "  ret void\n"
    "}\n"
    "define void @g_hop1_lit(ptr %j, ptr %b) #0 {\n"
    "  %d = load ptr, ptr @g_hop2_lit_inst, align 8\n"
    "  %s = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %f = load ptr, ptr %s, align 8\n"
    "  call void %f(ptr @g_hop2_lit_inst, ptr %b) "
      "\"pony.recorded_call\"=\"m_h\"\n"
    "  ret void\n"
    "}\n"
    "define void @ind_tr_stale_3arg(ptr %fn, ptr %s, ptr %op, ptr %b) #0 {\n"
    "  call void %fn(ptr %s, ptr %op, ptr %b) #12\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @after_rec_noalloc_dyn("
      "ptr %j, ptr %b) #1 {\n"
    "  call void @det_start(ptr %j, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @unmarked_ind_start(ptr %fn, ptr %j, ptr %b) #0 {\n"
    "  call void %fn(ptr %j, ptr %b) #14\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @after_rec_ind_decl("
      "ptr %j, ptr %b) #2 {\n"
    "  call void @nonmono_helper(ptr @decl_na_plain, ptr %j, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @after_rec_ind_dyn("
      "ptr %fn, ptr %b) #1 {\n"
    "  call void %fn(ptr @clean_inst, ptr %b) #14\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @nonmono_helper("
      "ptr %fn, ptr %j, ptr %b) #2 {\n"
    "  call void %fn(ptr %j, ptr %b) #14\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @after_rec_nonmono("
      "ptr %j, ptr %b) #2 {\n"
    "  call void @nonmono_helper(ptr @def_na_clean_target, "
      "ptr @clean_inst, ptr %b)\n"
    "  call void @nonmono_helper(ptr %b, ptr @clean_inst, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @g_hop5(ptr %j, ptr %b) #1 { ret void }\n"
    "define void @g_hop4(ptr %j, ptr %b) #0 {\n"
    "  %d = load ptr, ptr @g_hop5_inst, align 8\n"
    "  %s = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %f = load ptr, ptr %s, align 8\n"
    "  call void %f(ptr @g_hop5_inst, ptr %b) \"pony.recorded_call\"=\"m_h\"\n"
    "  ret void\n"
    "}\n"
    "define void @g_hop3(ptr %j, ptr %b) #0 {\n"
    "  %d = load ptr, ptr @g_hop4_inst, align 8\n"
    "  %s = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %f = load ptr, ptr %s, align 8\n"
    "  call void %f(ptr @g_hop4_inst, ptr %b) \"pony.recorded_call\"=\"m_h\"\n"
    "  ret void\n"
    "}\n"
    "define void @g_hop2(ptr %j, ptr %b) #0 {\n"
    "  %d = load ptr, ptr @g_hop3_inst, align 8\n"
    "  %s = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %f = load ptr, ptr %s, align 8\n"
    "  call void %f(ptr @g_hop3_inst, ptr %b) \"pony.recorded_call\"=\"m_h\"\n"
    "  ret void\n"
    "}\n"
    "define void @g_hop1(ptr %j, ptr %b) #0 {\n"
    "  %d = load ptr, ptr @g_hop2_inst, align 8\n"
    "  %s = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %f = load ptr, ptr %s, align 8\n"
    "  call void %f(ptr @g_hop2_inst, ptr %b) \"pony.recorded_call\"=\"m_h\"\n"
    "  ret void\n"
    "}\n"
    "define void @rec_tr_start(ptr %j, ptr %b) #0 {\n"
    "  call void @clean_target(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_j\"\n"
    "  call void @rec_tr_start(ptr %j, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define ptr @zero_rec_ret_ptr(ptr %b) #0 {\n"
    "  ret ptr %b\n"
    "}\n"
    "define available_externally ptr @held_ret_alloc(ptr %ctx) #2 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  ret ptr %p\n"
    "}\n"
    "define void @shared_with_dyn_tr(ptr %dyn_j, ptr %b) #1 {\n"
    "  call void @det_start(ptr %dyn_j, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @after_rec_calls_shared("
      "ptr %dyn_j, ptr %b) #1 {\n"
    "  call void @shared_with_dyn_tr(ptr %dyn_j, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @verified_reuse_start(ptr %dyn_j, ptr %b) #0 {\n"
    "  call void @after_rec_calls_shared(ptr %dyn_j, ptr %b) "
      "\"pony.recorded_call\"=\"m_sh\"\n"
    "  call void @shared_with_dyn_tr(ptr %dyn_j, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @after_rec_mixed_tr("
      "ptr %j, ptr %b) #1 {\n"
    "  %d = load ptr, ptr @decl_na_inst, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) #13\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @avail_ni_vt(ptr %j, ptr %b) #16 {\n"
    "  ret void\n"
    "}\n"
    "define void @hop_mixed_leaf("
      "ptr %a, ptr %b, ptr %c, ptr %d, ptr %x) #0 {\n"
    "  %desc = load ptr, ptr @def_na_clean_inst, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %desc, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr @clean_inst, ptr %x) #13\n"
    "  ret void\n"
    "}\n"
    "define i64 @stale_scalar_target(i1 %cond, ptr %ctx) #1 {\n"
    "  br i1 %cond, label %alloc, label %done\n"
    "alloc:\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "done:\n"
    "  ret i64 1\n"
    "}\n"
    "define available_externally void @rec_held_vt(ptr %b, i64 %n) #2 {\n"
    "  %c = icmp eq i64 %n, 0\n"
    "  br i1 %c, label %done, label %rec\n"
    "rec:\n"
    "  %m = sub i64 %n, 1\n"
    "  call void @rec_held_vt(ptr %b, i64 %m)\n"
    "  ret void\n"
    "done:\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @rec_held_const_vt("
      "ptr %op, ptr %b, i64 %n) #2 {\n"
    "  %d = load ptr, ptr %op, align 8\n"
    "  %s = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %s, align 8\n"
    "  call void %fn(ptr %op, ptr %b) \"pony.recorded_call\"=\"m_op\"\n"
    "  %c = icmp eq i64 %n, 0\n"
    "  br i1 %c, label %done, label %rec\n"
    "rec:\n"
    "  %m = sub i64 %n, 1\n"
    "  call void @rec_held_const_vt(ptr %op, ptr %b, i64 %m)\n"
    "  ret void\n"
    "done:\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @rec_held_const_start("
      "ptr %op, ptr %b, i64 %n) #0 {\n"
    "  call void @rec_held_const_vt(ptr %op, ptr %b, i64 %n)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @hist_mid_tr(ptr %op, ptr %b) #0 {\n"
    "  call void @hist_outer_held(ptr %op, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @hist_outer_held(ptr %op, ptr %b) #2 {\n"
    "  %d = load ptr, ptr %op, align 8\n"
    "  %s = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %s, align 8\n"
    "  call void %fn(ptr %op, ptr %b) \"pony.recorded_call\"=\"m_op\"\n"
    "  call void @hist_mid_tr(ptr %op, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @direct_avail_ni_start(ptr %b) #0 {\n"
    "  call void @avail_ni_vt(ptr @clean_inst, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @zero_rec_alloc(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @zero_rec_c_ffi() #0 {\n"
    "  call void @unknown_c_fn()\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @zero_rec_bare_ind(ptr %fn) #0 {\n"
    "  call void %fn()\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @zero_rec_virtual_ind(ptr %fn) #0 {\n"
    "  call void %fn() \"pony.virtual_call\"=\"m_v\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @zero_rec_unmarked_asm() #0 {\n"
    "  call void asm sideeffect \"\", \"\"()\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @zero_rec_noalloc_asm() #0 {\n"
    "  call void asm sideeffect \"\", \"\"() \"pony.noalloc\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally ptr @zero_rec_borrow_asm(ptr %p) #0 {\n"
    "  %q = call ptr asm sideeffect \"\", \"=r,0\"(ptr %p) "
      "\"pony.gc.borrow\"\n"
    "  ret ptr %q\n"
    "}\n"
    "define available_externally void @plain_canrun_helper("
      "ptr %fn, ptr %b) #1 {\n"
    "  call void %fn(ptr @clean_inst, ptr %b) #14\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @after_rec_plain_canrun("
      "ptr %j, ptr %b) #1 {\n"
    "  call void @plain_canrun_helper(ptr @def_na_dirty_target, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @after_rec_bare_ind("
      "ptr %j, ptr %b) #1 {\n"
    "  call void %b()\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @held_calls_bad_tr(ptr %x) #2 {\n"
    "  call void @def_na_dirty_target(ptr @clean_inst, ptr %x) #6\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @inlined_alloc_mid("
      "ptr %ctx, ptr %b) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @held_calls_bad_tr(ptr %p) \"pony.recorded_call\"=\"m_htr\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally ptr @plain_alloc_helper(ptr %ctx) #1 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  ret ptr %p\n"
    "}\n"
    "define available_externally void @inlined_helper_alloc_mid("
      "ptr %ctx, ptr %b) #0 {\n"
    "  %p = call ptr @plain_alloc_helper(ptr %ctx)\n"
    "  call void @held_calls_bad_tr(ptr %p) \"pony.recorded_call\"=\"m_htr\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @inlined_held_alloc_mid("
      "ptr %ctx, ptr %b) #0 {\n"
    "  %p = call ptr @held_ret_alloc(ptr %ctx)\n"
    "  call void @held_calls_bad_tr(ptr %p) \"pony.recorded_call\"=\"m_htr\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally ptr @non_ni_noalloc_alloc(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  ret ptr %p\n"
    "}\n"
    "define available_externally void @inlined_noalloc_alloc_mid("
      "ptr %ctx, ptr %b) #0 {\n"
    "  %p = call ptr @non_ni_noalloc_alloc(ptr %ctx)\n"
    "  call void @held_calls_bad_tr(ptr %p) \"pony.recorded_call\"=\"m_htr\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @held_calls_rec_tr(ptr %x) #2 {\n"
    "  call void @def_na_dirty_target(ptr @clean_inst, ptr %x) #13\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @inlined_alloc_rec_tr_mid("
      "ptr %ctx, ptr %b) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @held_calls_rec_tr(ptr %p) \"pony.recorded_call\"=\"m_htr\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @held_calls_decl_tr(ptr %x) #2 {\n"
    "  call void @decl_na_plain(ptr @clean_inst, ptr %x) #6\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @inlined_alloc_decl_tr_mid("
      "ptr %ctx, ptr %b) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @held_calls_decl_tr(ptr %p) \"pony.recorded_call\"=\"m_htr\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @held_calls_ind_na_tr("
      "ptr %fn, ptr %x) #2 {\n"
    "  call void %fn(ptr @clean_inst, ptr %x) #12\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @inlined_alloc_ind_na_tr_mid("
      "ptr %ctx, ptr %fn, ptr %b) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @held_calls_ind_na_tr(ptr %fn, ptr %p) "
      "\"pony.recorded_call\"=\"m_htr\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @no_alloc_ind_na_tr_mid("
      "ptr %fn, ptr %b) #0 {\n"
    "  call void @held_calls_ind_na_tr(ptr %fn, ptr %b) "
      "\"pony.recorded_call\"=\"m_htr\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @held_bare_ind_tr("
      "ptr %fn, ptr %b) #2 {\n"
    "  call void %fn(ptr %b) #17\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @after_rec_bare_ind_tr_mid("
      "ptr %fn, ptr %b) #0 {\n"
    "  call void @held_bare_ind_tr(ptr %fn, ptr %b) "
      "\"pony.recorded_call\"=\"m_htr\"\n"
    "  ret void\n"
    "}\n"
    "define void @user_ni_alloc_helper(ptr %ctx) #16 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @noninlined_alloc_tr_mid("
      "ptr %ctx, ptr %b) #0 {\n"
    "  call void @user_ni_alloc_helper(ptr %ctx)\n"
    "  call void @held_calls_bad_tr(ptr %b) \"pony.recorded_call\"=\"m_htr\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @cached_alloc_leaf(ptr %ctx) #1 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @cached_alloc_tr_mid("
      "ptr %ctx, ptr %b) #0 {\n"
    "  call void @cached_alloc_leaf(ptr %ctx) #15\n"
    "  call void @cached_alloc_leaf(ptr %ctx)\n"
    "  call void @held_calls_bad_tr(ptr %b) \"pony.recorded_call\"=\"m_htr\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @held_noop() #2 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @freeze_gep_start(ptr %j, ptr %b) #0 {\n"
    "  %f = freeze ptr %j\n"
    "  %d = load ptr, ptr %f, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %f, ptr %b) \"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define void @user_ni_calls_held(ptr %b) #16 {\n"
    "  call void @held_step(ptr @held_step_inst, ptr @clean_inst, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @noninlined_helper_mid(ptr %b) #0 {\n"
    "  call void @user_ni_calls_held(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @user_ni_calls_tr(ptr %b) #16 {\n"
    "  call void @det_start(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @noninlined_tr_mid(ptr %b) #0 {\n"
    "  call void @user_ni_calls_tr(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @shared_cache_held_prop(ptr %b) #2 {\n"
    "  %d = load ptr, ptr @held_step_inst, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr @held_step_inst, ptr @clean_inst, ptr %b) "
      "\"pony.recorded_call\"=\"m_s\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @pad_cache_inlined(ptr %b) #0 {\n"
    "  call void @shared_cache_held_prop(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @user_ni_calls_shared_cache(ptr %b) #16 {\n"
    "  call void @shared_cache_held_prop(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @cache_inlined_sep_mid(ptr %b) #0 {\n"
    "  call void @pad_cache_inlined(ptr %b) #6\n"
    "  call void @user_ni_calls_shared_cache(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @decl_non_noalloc_tr_before_mid("
      "ptr %b) #0 {\n"
    "  call void @det_ind_missing(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @held_calls_decl_non_noalloc_tr("
      "ptr %x) #2 {\n"
    "  call void @det_ind_missing(ptr @clean_inst, ptr %x) #6\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @inlined_alloc_decl_non_noalloc_tr_mid("
      "ptr %ctx, ptr %b) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @held_calls_decl_non_noalloc_tr(ptr %p) "
      "\"pony.recorded_call\"=\"m_htr\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @non_rpo_start(ptr %j, ptr %b) #0 {\n"
    "entry:\n"
    "  br label %bb_load\n"
    "bb_call:\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "bb_load:\n"
    "  %d = load ptr, ptr %j, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  br label %bb_call\n"
    "}\n"
    "define available_externally void @lit_cyc_noalloc("
      "ptr %j, ptr %b) #0 {\n"
    "  %d = load ptr, ptr %j, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_j\"\n"
    "  call void @lit_cyc_noalloc(ptr @clean_inst, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @after_rec_lit_cyc("
      "ptr %j, ptr %b) #2 {\n"
    "  call void @lit_cyc_noalloc(ptr @clean_inst, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @user_ni_na_leaf(i64 %n) #10 { ret void }\n"
    "define available_externally void @direct_rec_na_clean(i64 %n) #0 {\n"
    "  call void @user_ni_na_leaf(i64 %n) \"pony.recorded_call\"=\"m_na\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @non_ni_na_has_tr(i64 %n) #0 {\n"
    "  call void @zero_rec_c_ffi() #6\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @direct_rec_na_dirty(i64 %n) #0 {\n"
    "  call void @non_ni_na_has_tr(i64 %n) \"pony.recorded_call\"=\"m_na\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @ver_depth_leaf(ptr %b) #0 {\n"
    "  call void @clean_target(ptr @clean_inst, ptr %b) "
      "\"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @ver_depth_c1(ptr %b) #0 {\n"
    "  call void @ver_depth_leaf(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @ver_depth_c2(ptr %b) #0 {\n"
    "  call void @ver_depth_c1(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @ver_depth_c3(ptr %b) #0 {\n"
    "  call void @ver_depth_c2(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @ver_depth_c4(ptr %b) #0 {\n"
    "  call void @ver_depth_c3(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @ver_depth_c5(ptr %b) #0 {\n"
    "  call void @ver_depth_c4(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @ver_depth_pad(ptr %b) #0 {\n"
    "  call void @ver_depth_c5(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @ver_depth_start(ptr %b) #0 {\n"
    "  call void @ver_depth_c5(ptr %b)\n"
    "  call void @ver_depth_pad(ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @held_slh_merge() #18 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @root_hist_strip_a(ptr %b) #0 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @tuple_hop_start({ptr, ptr} %t) #0 {\n"
    "  %j = extractvalue {ptr, ptr} %t, 0\n"
    "  %b = extractvalue {ptr, ptr} %t, 1\n"
    "  %d = load ptr, ptr %j, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @tuple_job_a(ptr %j, ptr %b) #2 {\n"
    "  %t0 = insertvalue {ptr, ptr} poison, ptr @clean_inst, 0\n"
    "  %t1 = insertvalue {ptr, ptr} %t0, ptr %b, 1\n"
    "  call void @tuple_hop_start({ptr, ptr} %t1) #6\n"
    "  ret void\n"
    "}\n"
    "define void @tuple_i64_start({ptr, i64} %t, ptr %b) #0 {\n"
    "  %j = extractvalue {ptr, i64} %t, 0\n"
    "  %d = load ptr, ptr %j, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define void @hop_tr_step1("
      "ptr %a, ptr %b, ptr %c, ptr %d, ptr %x) #0 {\n"
    "  %desc = load ptr, ptr %a, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %desc, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %b, ptr %c, ptr %d, ptr null, ptr %x) #6\n"
    "  ret void\n"
    "}\n"
    "define void @hop_tr_step2("
      "ptr %a, ptr %b, ptr %c, ptr %d, ptr %x) #0 {\n"
    "  %desc = load ptr, ptr %a, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %desc, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %b, ptr %c, ptr %d, ptr null, ptr %x) #6\n"
    "  ret void\n"
    "}\n"
    "define void @hop_tr_step3("
      "ptr %a, ptr %b, ptr %c, ptr %d, ptr %x) #0 {\n"
    "  %desc = load ptr, ptr %a, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %desc, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %b, ptr %c, ptr %d, ptr null, ptr %x) #6\n"
    "  ret void\n"
    "}\n"
    "define void @hop_tr_step4("
      "ptr %a, ptr %b, ptr %c, ptr %d, ptr %x) #0 {\n"
    "  %desc = load ptr, ptr %a, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %desc, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %b, ptr %c, ptr %d, ptr null, ptr %x) #6\n"
    "  ret void\n"
    "}\n"
    "define void @hop_tr_leaf("
      "ptr %a, ptr %b, ptr %c, ptr %d, ptr %x) #0 {\n"
    "  call void @clean_target(ptr @clean_inst, ptr %x) "
      "\"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define void @unbox_clean_wrap(ptr %j, ptr %b) #1 {\n"
    "  call void @def_na_clean_target(ptr %j, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define void @unbox_dirty_wrap(ptr %j, ptr %b) #1 {\n"
    "  call void @def_na_dirty_target(ptr %j, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @held_ind_bad(ptr %fn, ptr %b) #2 {\n"
    "  call void %fn(ptr @clean_inst, ptr %b) #14\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @shared_hop_check("
      "ptr %s, ptr %b) #2 {\n"
    "  %d = load ptr, ptr @held_ind_bad_inst, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr @clean_target, ptr %b) "
      "\"pony.recorded_call\"=\"m_sh\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @hop_sh4(ptr %j, ptr %b) #2 {\n"
    "  %d = load ptr, ptr @shared_hop_inst, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr @shared_hop_inst, ptr %b) "
      "\"pony.recorded_call\"=\"m_h\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @hop_sh3(ptr %j, ptr %b) #2 {\n"
    "  %d = load ptr, ptr @hop_sh4_inst, align 8\n"
    "  %s = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %f = load ptr, ptr %s, align 8\n"
    "  call void %f(ptr @hop_sh4_inst, ptr %b) \"pony.recorded_call\"=\"m_h\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @hop_sh2(ptr %j, ptr %b) #2 {\n"
    "  %d = load ptr, ptr @hop_sh3_inst, align 8\n"
    "  %s = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %f = load ptr, ptr %s, align 8\n"
    "  call void %f(ptr @hop_sh3_inst, ptr %b) \"pony.recorded_call\"=\"m_h\"\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @pad_hop_w2(ptr %b) #0 {\n"
    "  call void @det_start(ptr @hop_sh4_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @pad_hop_w1(ptr %b) #0 {\n"
    "  call void @pad_hop_w2(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @hop_nonmono_start(ptr %b) #0 {\n"
    "  call void @pad_hop_w1(ptr %b) #6\n"
    "  call void @det_start(ptr @hop_sh2_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @held_store_alloc("
      "ptr %ctx, ptr %slot) #2 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store ptr %p, ptr %slot, align 8\n"
    "  ret void\n"
    "}\n"
    "define available_externally i64 @held_ret_zero() #2 {\n"
    "  ret i64 0\n"
    "}\n"
    "define void @nested_multi_ext_start({{ptr, ptr}, i64} %t, ptr %b) #0 {\n"
    "  %j = extractvalue {{ptr, ptr}, i64} %t, 0, 0\n"
    "  %d = load ptr, ptr %j, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_direct_recorded_held(ptr %b) #4 {\n"
    "  call void @direct_rec_held_start(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_direct_held_call(ptr %b) #4 {\n"
    "  call void @direct_held_start(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_nested_held_inline_bad(ptr %b) #4 {\n"
    "  call void @nested_held_inline_start(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_mixed_rec_tr_held(ptr %b) #4 {\n"
    "  call void @mixed_rec_tr_start(ptr @held_step_inst, "
      "ptr @held_step_inst, ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_mixed_rec_tr_noalloc(ptr %b) #4 {\n"
    "  call void @mixed_rec_tr_start(ptr @two_step_inst, "
      "ptr @held_step_inst, ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_mixed_rec_tr_noalloc_dyn("
      "ptr %dyn_op, ptr %b) #4 {\n"
    "  call void @mixed_rec_tr_start(ptr @two_step_inst, "
      "ptr @held_step_inst, ptr %dyn_op, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_mixed_rec_tr_noalloc_decl(ptr %b) #4 {\n"
    "  call void @mixed_rec_tr_2arg(ptr @decl_na_inst, "
      "ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_mixed_rec_tr_after_rec(ptr %b) #4 {\n"
    "  call void @det_start(ptr @after_rec_mixed_tr_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_mixed_rec_tr_hop_limit(ptr %b) #4 {\n"
    "  call void @hop_tr_step1(ptr @hop_tr2_inst, ptr @hop_tr3_inst, "
      "ptr @hop_mixed_leaf_inst, ptr null, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_def_ni_na_target(ptr %b) #4 {\n"
    "  call void @det_start(ptr @def_ni_na_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_rec_def_na_clean(ptr %b) #4 {\n"
    "  call void @det_start(ptr @def_na_clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_rec_def_na_dirty(ptr %b) #4 {\n"
    "  call void @det_start(ptr @def_na_dirty_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_plain_call_noinline_na(ptr %b) #4 {\n"
    "  call void @plain_ni_na_start(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_plain_call_noinline_held(ptr %b) #4 {\n"
    "  call void @plain_ni_held_start(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_ind_tr_det_copy(ptr %b) #4 {\n"
    "  call void @ind_tr_stale_2arg(ptr @det_ind_vt, "
      "ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_ind_tr_det_missing(ptr %b) #4 {\n"
    "  call void @ind_tr_non_na_2arg(ptr @det_ind_missing, "
      "ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_ind_tr_noalloc_missing(ptr %b) #4 {\n"
    "  call void @ind_tr_stale_2arg(ptr @det_ind_missing, "
      "ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_ind_tr_noalloc_avail_ni(ptr %b) #4 {\n"
    "  call void @ind_tr_stale_2arg(ptr @avail_ni_vt, "
      "ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_direct_noalloc_decl_clean(ptr %b) #4 {\n"
    "  call void @direct_noalloc_decl_start(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_direct_noalloc_avail_ni_clean(ptr %b) #4 {\n"
    "  call void @direct_noalloc_avail_ni_start(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_ind_tr_held_prop(ptr %b) #4 {\n"
    "  call void @ind_tr_stale_3arg(ptr @held_step, ptr @held_step_inst, "
      "ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal i64 @pos_stale_scalar_inline(ptr %ctx) #4 {\n"
    "  %r = call i64 @stale_scalar_target(i1 false, ptr %ctx) #12\n"
    "  ret i64 %r\n"
    "}\n"
    "define internal void @pos_rec_held_does_not_starve("
      "ptr %b, i64 %n) #4 {\n"
    "  call void @rec_held_vt(ptr %b, i64 %n)\n"
    "  call void @det_start(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_rec_held_const_dep(ptr %b, i64 %n) #4 {\n"
    "  call void @rec_held_const_start(ptr @clean_inst, ptr %b, i64 %n) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_preexisting_history_cycle(ptr %b) #4 {\n"
    "  call void @hist_outer_held(ptr @clean_inst, ptr %b)\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_avail_ni_no_copy(ptr %b) #4 {\n"
    "  call void @det_start(ptr @avail_ni_vt_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_direct_avail_ni_no_copy(ptr %b) #4 {\n"
    "  call void @direct_avail_ni_start(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_strip_alloc_callee(ptr %ctx) #4 {\n"
    "  call void @zero_rec_alloc(ptr %ctx) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_strip_c_ffi_callee() #4 {\n"
    "  call void @zero_rec_c_ffi() #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_strip_bare_ind_callee(ptr %fn) #4 {\n"
    "  call void @zero_rec_bare_ind(ptr %fn) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_after_rec_noalloc_dyn(ptr %b) #4 {\n"
    "  call void @det_start(ptr @after_rec_dyn_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_unmarked_can_run_noalloc_dyn("
      "ptr %fn, ptr %b) #4 {\n"
    "  call void @unmarked_ind_start(ptr %fn, ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_unmarked_can_run_noalloc_const(ptr %b) #4 {\n"
    "  call void @unmarked_ind_start(ptr @def_na_clean_target, "
      "ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_unmarked_can_run_noalloc_prop(ptr %b) #4 {\n"
    "  call void @unmarked_ind_start(ptr @det_start, ptr @clean_inst, "
      "ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_unmarked_ind_unbox_wrapper(ptr %b) #4 {\n"
    "  call void @unmarked_ind_start(ptr @unbox_clean_wrap, ptr @clean_inst, "
      "ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_unmarked_ind_unbox_dirty(ptr %b) #4 {\n"
    "  call void @unmarked_ind_start(ptr @unbox_dirty_wrap, ptr @clean_inst, "
      "ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_unmarked_ind_decl_before(ptr %b) #4 {\n"
    "  call void @unmarked_ind_start(ptr @decl_na_plain, ptr @clean_inst, "
      "ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_unmarked_ind_decl_after(ptr %b) #4 {\n"
    "  call void @det_start(ptr @after_rec_ind_decl_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_unmarked_ind_dyn_after(ptr %b) #4 {\n"
    "  call void @det_start(ptr @after_rec_ind_dyn_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_after_rec_const_nonmono(ptr %b) #4 {\n"
    "  call void @det_start(ptr @after_rec_nonmono_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_verified_hops_nonmono(ptr %b) #4 {\n"
    "  call void @hop_nonmono_start(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_rec_tr_cycle(ptr %b) #4 {\n"
    "  call void @rec_tr_start(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_five_hop_global_rec(ptr %b) #4 {\n"
    "  call void @det_start(ptr @g_hop1_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal ptr @pos_strip_ret_ptr(ptr %b) #4 {\n"
    "  %r = call ptr @zero_rec_ret_ptr(ptr %b) #6\n"
    "  ret ptr %r\n"
    "}\n"
    "define internal void @pos_skipped_after_held_inline("
      "ptr %ctx, ptr %dyn_j) #4 {\n"
    "  %p = call ptr @held_ret_alloc(ptr %ctx)\n"
    "  call void @det_start(ptr %dyn_j, ptr %p) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_alloca_invariant_after_held_inline("
      "ptr %ctx, ptr %dyn_j) #4 {\n"
    "  %slot = alloca ptr, align 8\n"
    "  call void @held_store_alloc(ptr %ctx, ptr %slot)\n"
    "  %p = load ptr, ptr %slot, align 8\n"
    "  call void @det_start(ptr %dyn_j, ptr %p) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_gep_index_after_held_inline(ptr %b) #4 {\n"
    "  %idx = call i64 @held_ret_zero()\n"
    "  %j = getelementptr inbounds %Obj, ptr @clean_inst, i64 %idx\n"
    "  call void @det_start(ptr %j, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_verified_after_rec_reuse("
      "ptr %dyn_j, ptr %b) #4 {\n"
    "  call void @verified_reuse_start(ptr %dyn_j, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_tuple_insert_i64(ptr %b) #4 {\n"
    "  %t0 = insertvalue {ptr, i64} poison, ptr @clean_inst, 0\n"
    "  %t1 = insertvalue {ptr, i64} %t0, i64 7, 1\n"
    "  call void @tuple_i64_start({ptr, i64} %t1, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_two_hop_tuple_bottom_up(ptr %b) #4 {\n"
    "  %t0 = insertvalue {ptr, ptr} poison, ptr @tuple_job_a_inst, 0\n"
    "  %t1 = insertvalue {ptr, ptr} %t0, ptr %b, 1\n"
    "  call void @tuple_hop_start({ptr, ptr} %t1) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_freeze_partial_tuple(ptr %b) #4 {\n"
    "  %t0 = insertvalue {ptr, ptr} poison, ptr @clean_inst, 0\n"
    "  %t1 = insertvalue {ptr, ptr} %t0, ptr %b, 1\n"
    "  %ft = freeze {ptr, ptr} %t1\n"
    "  call void @tuple_hop_start({ptr, ptr} %ft) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_nested_tuple_multi_extract(ptr %b) #4 {\n"
    "  %in0 = insertvalue {ptr, ptr} poison, ptr @clean_inst, 0\n"
    "  %in1 = insertvalue {ptr, ptr} %in0, ptr %b, 1\n"
    "  %out0 = insertvalue {{ptr, ptr}, i64} poison, {ptr, ptr} %in1, 0\n"
    "  %out1 = insertvalue {{ptr, ptr}, i64} %out0, i64 7, 1\n"
    "  call void @nested_multi_ext_start({{ptr, ptr}, i64} %out1, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_indirect_tr_three_hop(ptr %b) #4 {\n"
    "  call void @hop_tr_step1(ptr @hop_tr2_inst, ptr @hop_tr3_inst, "
      "ptr @hop_tr_leaf_inst, ptr null, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_indirect_tr_hop_limit(ptr %b) #4 {\n"
    "  call void @hop_tr_step1(ptr @hop_tr2_inst, ptr @hop_tr3_inst, "
      "ptr @hop_tr4_inst, ptr @hop_tr_leaf_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_same_fn_tr_history(ptr %b) #4 {\n"
    "  call void @hop_tr_step1(ptr @hop_tr1_inst, ptr @hop_tr_leaf_inst, "
      "ptr null, ptr null, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_strip_virtual_ind_callee(ptr %fn) #4 {\n"
    "  call void @zero_rec_virtual_ind(ptr %fn) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_root_hist_cycle_strip(ptr %b) #4 {\n"
    "  call void @root_hist_strip_a(ptr %b) #6, !inline_history !1\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_inner_callsite_history(ptr %b) #4 {\n"
    "  call void @inner_hist_start(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_intermediate_callsite_history(ptr %b) #4 {\n"
    "  call void @inter_hist_a(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_verified_history_reuse(ptr %b) #4 {\n"
    "  call void @ver_hist_start(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_four_hop_literal_noalloc_fifth_hop("
      "ptr %b) #4 {\n"
    "  call void @det_start(ptr @g_hop1_lit_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_plain_helper_const_can_run_noalloc("
      "ptr %b) #4 {\n"
    "  call void @det_start(ptr @plain_canrun_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_after_rec_bare_ind(ptr %b) #4 {\n"
    "  call void @det_start(ptr @after_rec_bare_ind_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_inlined_alloc_nested_tr("
      "ptr %ctx, ptr %b) #4 {\n"
    "  call void @inlined_alloc_mid(ptr %ctx, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_inlined_helper_alloc_nested_tr("
      "ptr %ctx, ptr %b) #4 {\n"
    "  call void @inlined_helper_alloc_mid(ptr %ctx, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_strip_unmarked_asm() #4 {\n"
    "  call void @zero_rec_unmarked_asm() #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_strip_noalloc_asm() #4 {\n"
    "  call void @zero_rec_noalloc_asm() #6\n"
    "  ret void\n"
    "}\n"
    "define internal ptr @pos_strip_borrow_asm(ptr %p) #4 {\n"
    "  %r = call ptr @zero_rec_borrow_asm(ptr %p) #6\n"
    "  ret ptr %r\n"
    "}\n"
    "define internal void @neg_inlined_held_alloc_nested_tr("
      "ptr %ctx, ptr %b) #4 {\n"
    "  call void @inlined_held_alloc_mid(ptr %ctx, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_inlined_noalloc_alloc_nested_tr("
      "ptr %ctx, ptr %b) #4 {\n"
    "  call void @inlined_noalloc_alloc_mid(ptr %ctx, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_inlined_alloc_rec_tr(ptr %ctx, ptr %b) #4 {\n"
    "  call void @inlined_alloc_rec_tr_mid(ptr %ctx, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_inlined_alloc_decl_tr(ptr %ctx, ptr %b) #4 {\n"
    "  call void @inlined_alloc_decl_tr_mid(ptr %ctx, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_inlined_alloc_ind_na_tr("
      "ptr %ctx, ptr %fn, ptr %b) #4 {\n"
    "  call void @inlined_alloc_ind_na_tr_mid(ptr %ctx, ptr %fn, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_no_alloc_ind_na_tr(ptr %fn, ptr %b) #4 {\n"
    "  call void @no_alloc_ind_na_tr_mid(ptr %fn, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_after_rec_bare_ind_tr(ptr %fn, ptr %b) #4 {\n"
    "  call void @after_rec_bare_ind_tr_mid(ptr %fn, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_noninlined_alloc_nested_tr("
      "ptr %ctx, ptr %b) #4 {\n"
    "  call void @noninlined_alloc_tr_mid(ptr %ctx, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_verified_cache_inlined_alloc_tr("
      "ptr %ctx, ptr %b) #4 {\n"
    "  call void @cached_alloc_tr_mid(ptr %ctx, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_phi_origin_after_invoke_inline("
      "i1 %cond, ptr %dyn_j, ptr %b) #4 "
      "personality ptr @__gxx_personality_v0 {\n"
    "entry:\n"
    "  br i1 %cond, label %left, label %right\n"
    "left:\n"
    "  invoke void @held_noop() to label %ret unwind label %lpad\n"
    "right:\n"
    "  invoke void @unknown_c_fn() to label %ret unwind label %lpad\n"
    "ret:\n"
    "  ret void\n"
    "lpad:\n"
    "  %j = phi ptr [ %dyn_j, %left ], [ @clean_inst, %right ]\n"
    "  %lp = landingpad { ptr, i32 } cleanup\n"
    "  call void @det_start(ptr %j, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_freeze_poison_gep_const(ptr %b) #4 {\n"
    "  call void @freeze_gep_start("
      "ptr getelementptr inbounds (i8, ptr @pair_objs_edge, i64 8), "
      "ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_noninlined_helper_held_prop(ptr %b) #4 {\n"
    "  call void @noninlined_helper_mid(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_noninlined_helper_tr_req(ptr %b) #4 {\n"
    "  call void @noninlined_tr_mid(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_verified_cache_inlined_sep(ptr %b) #4 {\n"
    "  call void @cache_inlined_sep_mid(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_decl_non_noalloc_tr_before(ptr %b) #4 {\n"
    "  call void @decl_non_noalloc_tr_before_mid(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_inlined_alloc_decl_non_noalloc_tr("
      "ptr %ctx, ptr %b) #4 {\n"
    "  call void @inlined_alloc_decl_non_noalloc_tr_mid(ptr %ctx, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_const_struct_tuple_devirt(ptr %b) #4 {\n"
    "  %t1 = insertvalue {ptr, ptr} {ptr @tuple_job_a_inst, ptr poison}, "
      "ptr %b, 1\n"
    "  call void @tuple_hop_start({ptr, ptr} %t1) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_non_rpo_callee_devirt(ptr %b) #4 {\n"
    "  call void @non_rpo_start(ptr @clean_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_after_rec_lit_const_cycle(ptr %b) #4 {\n"
    "  call void @det_start(ptr @after_rec_lit_cyc_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @pos_strip_direct_rec_noalloc(i64 %n) #4 {\n"
    "  call void @direct_rec_na_clean(i64 %n) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_strip_direct_rec_noalloc_dirty(i64 %n) #4 {\n"
    "  call void @direct_rec_na_dirty(i64 %n) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_verified_depth_guard(ptr %b) #4 {\n"
    "  call void @ver_depth_start(ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @smoke_fn_attrs_change(ptr %dyn_j, ptr %b) #4 {\n"
    "  call void @held_slh_merge()\n"
    "  call void @det_start(ptr %dyn_j, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define internal void @neg_inline_fail_arg_restore(ptr %b) #4 {\n"
    "  call void @det_start(ptr @clean_inst, ptr %b) #6 "
      "[ \"unknown_bundle\"() ]\n"
    "  ret void\n"
    "}\n"
    "define internal ptr @pos_inline_fail_strip_keep(ptr %b) #4 {\n"
    "  %r = call ptr @zero_rec_ret_ptr(ptr %b) #6 [ \"unknown_bundle\"() ]\n"
    "  ret ptr %r\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { noinline noduplicate noipa \"pony.held_checked\"=\"\" "
      "\"pony.virtual_target\"=\"vt\" \"pony.generated\" }\n"
    "attributes #4 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #6 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n"
    "attributes #10 = { noinline \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #11 = { noinline \"pony.held_inline\" \"pony.noalloc\" "
      "\"pony.generated\" }\n"
    "attributes #12 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" \"pony.can_run_noalloc\" }\n"
    "attributes #13 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.recorded_call\"=\"m_mix\" }\n"
    "attributes #14 = { \"pony.noalloc\" \"pony.can_run_noalloc\" }\n"
    "attributes #15 = { noinline }\n"
    "attributes #16 = { noinline \"pony.generated\" }\n"
    "attributes #17 = { noinline \"pony.target_reach_noinline\" }\n"
    "attributes #18 = { noinline noduplicate noipa speculative_load_hardening "
      "\"pony.held_checked\"=\"\" \"pony.virtual_target\"=\"vt\" "
      "\"pony.generated\" }\n"
    "!0 = !{ptr @det_ind_vt}\n"
    "!1 = !{ptr @root_hist_strip_a}\n"
    "!2 = !{ptr @held_step}\n");
  run_stages();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(has_call("plain_ni_held_start", "held_step"));

  EXPECT_FALSE(has_call("pos_direct_recorded_held", "direct_rec_held_start"));
  EXPECT_FALSE(has_call("pos_direct_held_call", "direct_held_start"));
  EXPECT_FALSE(has_call("pos_mixed_rec_tr_held", "mixed_rec_tr_start"));
  EXPECT_FALSE(has_call("pos_mixed_rec_tr_noalloc", "mixed_rec_tr_start"));
  EXPECT_FALSE(has_call("pos_mixed_rec_tr_after_rec", "det_start"));
  EXPECT_FALSE(has_call("pos_def_ni_na_target", "det_start"));
  EXPECT_FALSE(has_call("pos_rec_def_na_clean", "det_start"));
  EXPECT_FALSE(has_call("pos_plain_call_noinline_na", "plain_ni_na_start"));
  EXPECT_FALSE(has_call("pos_ind_tr_det_copy", "ind_tr_stale_2arg"));
  EXPECT_FALSE(has_call("pos_ind_tr_held_prop", "ind_tr_stale_3arg"));
  EXPECT_FALSE(has_call("pos_stale_scalar_inline", "stale_scalar_target"));
  EXPECT_FALSE(has_call("pos_rec_held_does_not_starve", "det_start"));
  EXPECT_TRUE(has_call("pos_rec_held_does_not_starve", "rec_held_vt"));
  EXPECT_FALSE(has_call("neg_preexisting_history_cycle", "hist_outer_held"));
  EXPECT_FALSE(has_call("pos_two_hop_tuple_bottom_up", "tuple_hop_start"));
  EXPECT_FALSE(has_call("pos_two_hop_tuple_bottom_up", "tuple_job_a"));
  EXPECT_TRUE(has_call("pos_two_hop_tuple_bottom_up", "clean_target"));
  EXPECT_FALSE(
    has_call("pos_unmarked_can_run_noalloc_const", "unmarked_ind_start"));
  EXPECT_FALSE(
    has_call("pos_unmarked_ind_unbox_wrapper", "unmarked_ind_start"));
  EXPECT_FALSE(has_call("pos_unmarked_ind_decl_after", "det_start"));
  EXPECT_FALSE(has_call("pos_strip_ret_ptr", "zero_rec_ret_ptr"));
  EXPECT_FALSE(has_call("pos_strip_noalloc_asm", "zero_rec_noalloc_asm"));
  EXPECT_FALSE(has_call("pos_strip_borrow_asm", "zero_rec_borrow_asm"));
  EXPECT_FALSE(has_call("pos_no_alloc_ind_na_tr", "no_alloc_ind_na_tr_mid"));
  EXPECT_FALSE(
    has_call("pos_noninlined_alloc_nested_tr", "noninlined_alloc_tr_mid"));
  EXPECT_FALSE(
    has_call("pos_phi_origin_after_invoke_inline", "held_noop"));
  EXPECT_FALSE(
    has_call("pos_phi_origin_after_invoke_inline", "det_start"));
  EXPECT_FALSE(has_call("pos_const_struct_tuple_devirt", "tuple_hop_start"));
  EXPECT_FALSE(has_call("pos_const_struct_tuple_devirt", "tuple_job_a"));
  EXPECT_TRUE(has_call("pos_const_struct_tuple_devirt", "clean_target"));
  EXPECT_FALSE(has_call("pos_non_rpo_callee_devirt", "non_rpo_start"));
  EXPECT_TRUE(has_call("pos_non_rpo_callee_devirt", "clean_target"));
  EXPECT_FALSE(
    has_call("pos_strip_direct_rec_noalloc", "direct_rec_na_clean"));
  // Exercises crash and iterator safety of cache invalidation when inlining
  // merges a caller attribute (mergeFnAttrs and hasCompatibleFnAttrs are
  // disjoint on default targets).
  EXPECT_FALSE(has_call("smoke_fn_attrs_change", "held_slh_merge"));
  EXPECT_TRUE(module->getFunction("smoke_fn_attrs_change")
    ->hasFnAttribute(llvm::Attribute::SpeculativeLoadHardening));
  EXPECT_TRUE(has_call("smoke_fn_attrs_change", "det_start"));
  EXPECT_TRUE(kept("smoke_fn_attrs_change", "det_start"));
  EXPECT_TRUE(has_tr_attr("smoke_fn_attrs_change", "det_start"));
  EXPECT_TRUE(has_call("pos_inline_fail_strip_keep", "zero_rec_ret_ptr"));
  EXPECT_FALSE(kept("pos_inline_fail_strip_keep", "zero_rec_ret_ptr"));
  EXPECT_FALSE(has_tr_attr("pos_inline_fail_strip_keep", "zero_rec_ret_ptr"));
  EXPECT_FALSE(has_call("pos_skipped_after_held_inline", "held_ret_alloc"));
  EXPECT_FALSE(has_call("pos_skipped_after_held_inline", "det_start"));
  EXPECT_FALSE(
    has_call("pos_alloca_invariant_after_held_inline", "held_store_alloc"));
  EXPECT_FALSE(
    has_call("pos_alloca_invariant_after_held_inline", "det_start"));
  EXPECT_FALSE(has_call("pos_gep_index_after_held_inline", "held_ret_zero"));
  EXPECT_FALSE(has_call("pos_gep_index_after_held_inline", "det_start"));
  EXPECT_FALSE(has_call("pos_tuple_insert_i64", "tuple_i64_start"));
  EXPECT_FALSE(has_call("pos_indirect_tr_three_hop", "hop_tr_step1"));
  EXPECT_FALSE(has_call("pos_indirect_tr_three_hop", "hop_tr_step2"));
  EXPECT_FALSE(has_call("pos_indirect_tr_three_hop", "hop_tr_step3"));
  EXPECT_FALSE(has_call("pos_indirect_tr_three_hop", "hop_tr_leaf"));
  EXPECT_TRUE(has_call("pos_indirect_tr_three_hop", "clean_target"));
  EXPECT_TRUE(has_call("pos_root_hist_cycle_strip", "root_hist_strip_a"));
  EXPECT_FALSE(kept("pos_root_hist_cycle_strip", "root_hist_strip_a"));
  EXPECT_FALSE(has_tr_attr("pos_root_hist_cycle_strip", "root_hist_strip_a"));
  EXPECT_FALSE(has_call("pos_ind_tr_noalloc_missing", "ind_tr_stale_2arg"));
  EXPECT_FALSE(has_call("pos_ind_tr_noalloc_avail_ni", "ind_tr_stale_2arg"));
  EXPECT_FALSE(
    has_call("pos_direct_noalloc_decl_clean", "direct_noalloc_decl_start"));
  EXPECT_FALSE(has_call("pos_direct_noalloc_avail_ni_clean",
    "direct_noalloc_avail_ni_start"));

  const std::pair<const char*, const char*> edge_held_cases[] = {
    {"neg_nested_held_inline_bad", "nested_held_inline_start"},
    {"neg_mixed_rec_tr_noalloc_dyn", "mixed_rec_tr_start"},
    {"neg_mixed_rec_tr_noalloc_decl", "mixed_rec_tr_2arg"},
    {"neg_mixed_rec_tr_hop_limit", "hop_tr_step1"},
    {"neg_rec_def_na_dirty", "det_start"},
    {"neg_plain_call_noinline_held", "plain_ni_held_start"},
    {"neg_ind_tr_det_missing", "ind_tr_non_na_2arg"},
    {"neg_avail_ni_no_copy", "det_start"},
    {"neg_direct_avail_ni_no_copy", "direct_avail_ni_start"},
    {"neg_rec_held_const_dep", "rec_held_const_start"},
    {"neg_preexisting_history_cycle", "hist_mid_tr"},
    {"neg_strip_alloc_callee", "zero_rec_alloc"},
    {"neg_strip_c_ffi_callee", "zero_rec_c_ffi"},
    {"neg_strip_bare_ind_callee", "zero_rec_bare_ind"},
    {"neg_strip_virtual_ind_callee", "zero_rec_virtual_ind"},
    {"neg_freeze_partial_tuple", "tuple_hop_start"},
    {"neg_after_rec_noalloc_dyn", "det_start"},
    {"neg_unmarked_can_run_noalloc_dyn", "unmarked_ind_start"},
    {"neg_unmarked_can_run_noalloc_prop", "unmarked_ind_start"},
    {"neg_unmarked_ind_unbox_dirty", "unmarked_ind_start"},
    {"neg_unmarked_ind_decl_before", "unmarked_ind_start"},
    {"neg_after_rec_const_nonmono", "det_start"},
    {"neg_verified_hops_nonmono", "hop_nonmono_start"},
    {"neg_rec_tr_cycle", "rec_tr_start"},
    {"neg_five_hop_global_rec", "det_start"},
    {"neg_verified_after_rec_reuse", "verified_reuse_start"},
    {"neg_indirect_tr_hop_limit", "hop_tr_step1"},
    {"neg_same_fn_tr_history", "hop_tr_step1"},
    {"neg_inner_callsite_history", "inner_hist_start"},
    {"neg_intermediate_callsite_history", "inter_hist_a"},
    {"neg_verified_history_reuse", "ver_hist_start"},
    {"neg_four_hop_literal_noalloc_fifth_hop", "det_start"},
    {"neg_unmarked_ind_dyn_after", "det_start"},
    {"neg_plain_helper_const_can_run_noalloc", "det_start"},
    {"neg_after_rec_bare_ind", "det_start"},
    {"neg_inlined_alloc_nested_tr", "inlined_alloc_mid"},
    {"neg_inlined_helper_alloc_nested_tr", "inlined_helper_alloc_mid"},
    {"neg_inlined_held_alloc_nested_tr", "inlined_held_alloc_mid"},
    {"neg_inlined_noalloc_alloc_nested_tr", "inlined_noalloc_alloc_mid"},
    {"neg_inlined_alloc_rec_tr", "inlined_alloc_rec_tr_mid"},
    {"neg_inlined_alloc_decl_tr", "inlined_alloc_decl_tr_mid"},
    {"neg_inlined_alloc_ind_na_tr", "inlined_alloc_ind_na_tr_mid"},
    {"neg_after_rec_bare_ind_tr", "after_rec_bare_ind_tr_mid"},
    {"neg_verified_cache_inlined_alloc_tr", "cached_alloc_tr_mid"},
    {"neg_freeze_poison_gep_const", "freeze_gep_start"},
    {"neg_noninlined_helper_held_prop", "noninlined_helper_mid"},
    {"neg_noninlined_helper_tr_req", "noninlined_tr_mid"},
    {"neg_verified_cache_inlined_sep", "cache_inlined_sep_mid"},
    {"neg_decl_non_noalloc_tr_before", "decl_non_noalloc_tr_before_mid"},
    {"neg_inlined_alloc_decl_non_noalloc_tr",
      "inlined_alloc_decl_non_noalloc_tr_mid"},
    {"neg_after_rec_lit_const_cycle", "det_start"},
    {"neg_strip_direct_rec_noalloc_dirty", "direct_rec_na_dirty"},
    {"neg_verified_depth_guard", "ver_depth_start"},
    {"neg_strip_unmarked_asm", "zero_rec_unmarked_asm"},
    {"neg_inline_fail_arg_restore", "det_start"},
  };

  // Only the second stage follows the multi-index extract.
  EXPECT_EQ(!GetParam(),
    has_call("pos_nested_tuple_multi_extract", "nested_multi_ext_start"));
  EXPECT_EQ(GetParam(),
    has_call("pos_nested_tuple_multi_extract", "clean_target"));

  for(const auto& [caller, callee] : edge_held_cases)
  {
    EXPECT_TRUE(has_call(caller, callee)) << caller;
    EXPECT_TRUE(kept(caller, callee)) << caller;
    EXPECT_TRUE(has_tr_attr(caller, callee)) << caller;
  }
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsFallbackWithoutCompilerUsed)
{
  parse(
    "%Desc = type { ptr, ptr }\n"
    "%Obj = type { ptr }\n"
    "@det_desc = available_externally constant %Desc { ptr null, ptr @det }\n"
    "@det_inst = available_externally constant %Obj { ptr @det_desc }\n"
    "declare void @det(ptr, ptr) #1\n"
    "define internal void @det.copy(ptr %j, ptr %b) #4 "
      "!pony.noalloc.checked_copy !0 {\n"
    "  ret void\n"
    "}\n"
    "define void @start(ptr %j, ptr %b) #0 {\n"
    "  %d = load ptr, ptr %j, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define void @caller(ptr %b) #0 {\n"
    "  call void @start(ptr @det_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #4 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #6 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n"
    "!0 = !{ptr @det}\n");
  run_inline_held();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("caller", "start"));
}

TEST_F(NoAllocIRTest, InlineHeldCheckedTargetsReuseAcrossModules)
{
  const char* mod_with_used =
    "%Desc = type { ptr, ptr }\n"
    "%Obj = type { ptr }\n"
    "@llvm.compiler.used = appending global [1 x ptr] [ptr @det.copy], "
      "section \"llvm.metadata\"\n"
    "@det_desc = available_externally constant %Desc { ptr null, ptr @det }\n"
    "@det_inst = available_externally constant %Obj { ptr @det_desc }\n"
    "declare void @det(ptr, ptr) #1\n"
    "define internal void @det.copy(ptr %j, ptr %b) #4 "
      "!pony.noalloc.checked_copy !0 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @start(ptr %j, ptr %b) #0 {\n"
    "  %d = load ptr, ptr %j, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define void @caller(ptr %b) #0 {\n"
    "  call void @start(ptr @det_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #4 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #6 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n"
    "!0 = !{ptr @det}\n";

  const char* mod_with_other_used =
    "%Desc = type { ptr, ptr }\n"
    "%Obj = type { ptr }\n"
    "@llvm.compiler.used = appending global [1 x ptr] [ptr @other_fn], "
      "section \"llvm.metadata\"\n"
    "@det_desc = available_externally constant %Desc { ptr null, ptr @det }\n"
    "@det_inst = available_externally constant %Obj { ptr @det_desc }\n"
    "declare void @det(ptr, ptr) #1\n"
    "define internal void @other_fn() #1 { ret void }\n"
    "define available_externally void @start(ptr %j, ptr %b) #0 {\n"
    "  %d = load ptr, ptr %j, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define void @caller(ptr %b) #0 {\n"
    "  call void @start(ptr @det_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #6 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n";

  const char* mod_no_used_with_copy =
    "%Desc = type { ptr, ptr }\n"
    "%Obj = type { ptr }\n"
    "@det_desc = available_externally constant %Desc { ptr null, ptr @det }\n"
    "@det_inst = available_externally constant %Obj { ptr @det_desc }\n"
    "declare void @det(ptr, ptr) #1\n"
    "define internal void @det.copy(ptr %j, ptr %b) #4 "
      "!pony.noalloc.checked_copy !0 {\n"
    "  ret void\n"
    "}\n"
    "define available_externally void @start(ptr %j, ptr %b) #0 {\n"
    "  %d = load ptr, ptr %j, align 8\n"
    "  %slot = getelementptr inbounds i8, ptr %d, i64 8\n"
    "  %fn = load ptr, ptr %slot, align 8\n"
    "  call void %fn(ptr %j, ptr %b) \"pony.recorded_call\"=\"m_j\"\n"
    "  ret void\n"
    "}\n"
    "define void @caller1(ptr %b) #0 {\n"
    "  call void @start(ptr @det_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "define void @caller2(ptr %b) #1 {\n"
    "  call void @start(ptr @det_inst, ptr %b) #6\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #4 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #6 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n"
    "!0 = !{ptr @det}\n";

  using Pass = pony::InlineHeldCheckedTargets;
  Pass pass(Pass::Stage::First);
  pony::InlineHeldCheckedTargets moved(std::move(pass));
  pass = std::move(moved);
  llvm::CGSCCPassManager CGPM;
  CGPM.addPass(std::move(pass));
  llvm::ModulePassManager MPM;
  MPM.addPass(llvm::createModuleToPostOrderCGSCCPassAdaptor(std::move(CGPM)));

  auto run_mpm = [&]()
  {
    llvm::PassBuilder PB;
    llvm::LoopAnalysisManager LAM;
    llvm::FunctionAnalysisManager FAM;
    llvm::CGSCCAnalysisManager CGAM;
    llvm::ModuleAnalysisManager MAM;
    PB.registerModuleAnalyses(MAM);
    PB.registerCGSCCAnalyses(CGAM);
    PB.registerFunctionAnalyses(FAM);
    PB.registerLoopAnalyses(LAM);
    PB.crossRegisterProxies(LAM, FAM, CGAM, MAM);
    MPM.run(*module, MAM);
  };

  parse(mod_with_used);
  run_mpm();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("caller", "start"));

  // Same 1-operand @llvm.compiler.used count in a new module exercises WeakVH
  // invalidation (compiler_used_gv != gv).
  parse(mod_with_other_used);
  run_mpm();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(has_call("caller", "start"));
  EXPECT_TRUE(kept("caller", "start"));
  EXPECT_TRUE(has_tr_attr("caller", "start"));

  // Same Module without @llvm.compiler.used (gv == nullptr, ops == 0): after
  // erasing @det.copy, re-running on @caller2 exercises the gv != nullptr
  // guard so stale copy mappings are not reused.
  parse(mod_no_used_with_copy);
  run_mpm();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_FALSE(has_call("caller1", "start"));
  module->getFunction("det.copy")->eraseFromParent();
  module->getFunction("caller2")->addFnAttr(PONY_ATTR_NOALLOC);
  run_mpm();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(has_call("caller2", "start"));
  EXPECT_TRUE(kept("caller2", "start"));
  EXPECT_TRUE(has_tr_attr("caller2", "start"));
}

TEST_F(NoAllocIRTest, ResolveCheckedCallsRedirectsPromotesAndCleansUp)
{
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "@llvm.compiler.used = appending global [8 x ptr] "
      "[ptr @imp_noinline.copy, ptr @imp_bare.copy, ptr @imp_hop1.copy, "
      "ptr @dead.copy, ptr @local_held.noalloc_unchecked, "
      "ptr @held_uninlined.noalloc_unchecked, ptr @pre_vt.noalloc_version, "
      "ptr @imp_tr_noalloc.copy], "
      "section \"llvm.metadata\"\n"
    "@keep_decl = constant [1 x ptr] [ptr @imp_held_decl]\n"
    "@ext_table = constant [1 x ptr] [ptr @addr_taken_helper]\n"
    "declare i64 @imp_noinline({ptr, i64}) #2\n"
    "declare i64 @imp_tr_noalloc({ptr, i64}) #0\n"
    "declare i64 @imp_bare(ptr) #3\n"
    "declare i64 @imp_hop1(ptr) #2\n"
    "declare void @imp_held_decl() #7\n"
    "define internal i64 @imp_noinline.copy({ptr, i64} %t) #4 "
      "!pony.noalloc.checked_copy !0 {\n"
    "  %p = extractvalue {ptr, i64} %t, 0\n"
    "  %v = load i64, ptr %p\n"
    "  %k = extractvalue {ptr, i64} %t, 1\n"
    "  %r = add i64 %v, %k\n"
    "  ret i64 %r\n"
    "}\n"
    "define internal i64 @imp_tr_noalloc.copy({ptr, i64} %t) #4 "
      "!pony.noalloc.checked_copy !7 {\n"
    "  %p = extractvalue {ptr, i64} %t, 0\n"
    "  call void %p() \"pony.recorded_call\"=\"m_dyn\"\n"
    "  %v = load i64, ptr %p\n"
    "  %k = extractvalue {ptr, i64} %t, 1\n"
    "  %r = add i64 %v, %k\n"
    "  ret i64 %r\n"
    "}\n"
    "define internal i64 @imp_bare.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !1 {\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "define internal i64 @imp_bare.copy.specialized.1(ptr %p) #4 "
      "!pony.noalloc.checked_copy !1 {\n"
    "  ret i64 999\n"
    "}\n"
    "define internal i64 @imp_hop1.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !4 {\n"
    "  %v = call i64 @imp_bare(ptr %p)\n"
    "  ret i64 %v\n"
    "}\n"
    "define internal void @dead.copy() #4 !pony.noalloc.checked_copy !2 {\n"
    "  ret void\n"
    "}\n"
    "declare void @tr_decl() #0\n"
    "define internal i64 @shared_helper(ptr %p) #1 {\n"
    "  call void @tr_decl() #10\n"
    "  %r = call i64 @imp_bare(ptr %p)\n"
    "  ret i64 %r\n"
    "}\n"
    "define internal i64 @addr_taken_helper(ptr %p) #1 {\n"
    "  %r = call i64 @imp_bare(ptr %p)\n"
    "  ret i64 %r\n"
    "}\n"
    "define internal i64 @clean_helper({ptr, i64} %t) #1 {\n"
    "  %r = call i64 @imp_noinline({ptr, i64} %t) \"pony.noalloc\"\n"
    "  ret i64 %r\n"
    "}\n"
    "define internal i64 @mid_shared({ptr, i64} %t) #1 {\n"
    "  %r = call i64 @imp_noinline({ptr, i64} %t) \"pony.noalloc\"\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @local_noalloc_mid({ptr, i64} %t) #2 {\n"
    "  %r = call i64 @mid_shared({ptr, i64} %t)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @local_held(ptr %p) #6 {\n"
    "  ret i64 1\n"
    "}\n"
    "define internal i64 @local_held.noalloc_unchecked(ptr %p, ptr %fn) #1 "
      "!pony.noalloc.unchecked !3 {\n"
    "  %r = call i64 @shared_helper(ptr %p)\n"
    "  %t0 = insertvalue {ptr, i64} poison, ptr %p, 0\n"
    "  %t1 = insertvalue {ptr, i64} %t0, i64 1, 1\n"
    "  %m = call i64 @mid_shared({ptr, i64} %t1)\n"
    "  %c = call i64 @clean_helper({ptr, i64} %t1)\n"
    "  %ind = call i64 %fn(ptr %p)\n"
    "  %s0 = add i64 %r, %m\n"
    "  %s1 = add i64 %s0, %c\n"
    "  %s2 = add i64 %s1, %ind\n"
    "  ret i64 %s2\n"
    "}\n"
    "define i64 @held_uninlined(ptr %p) #11 {\n"
    "  call void @tr_decl() #10\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "define internal i64 @held_uninlined.noalloc_unchecked(ptr %p) #1 "
      "!pony.noalloc.unchecked !5 {\n"
    "  ret i64 0\n"
    "}\n"
    "define i64 @pre_vt(ptr %p) #12 {\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "define internal i64 @pre_vt.noalloc_version(ptr %p) #1 "
      "!pony.noalloc.version !6 {\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @unv_vt(ptr %ctx, i64 %n) #5 {\n"
    "  %c = icmp eq i64 %n, 0\n"
    "  br i1 %c, label %base, label %rec\n"
    "rec:\n"
    "  %m = sub i64 %n, 1\n"
    "  %rr = call i64 @unv_vt(ptr %ctx, i64 %m)\n"
    "  ret i64 %rr\n"
    "base:\n"
    "  call void @tr_decl() #10\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 5, ptr %p\n"
    "  %r = call i64 @imp_bare(ptr %p)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @unv_vt_via_noalloc(ptr %ctx) #8 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 6, ptr %p\n"
    "  %t0 = insertvalue {ptr, i64} poison, ptr %p, 0\n"
    "  %t1 = insertvalue {ptr, i64} %t0, i64 2, 1\n"
    "  %r = call i64 @local_noalloc_mid({ptr, i64} %t1) \"pony.noalloc\"\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @unv_vt_clean({ptr, i64} %t) #9 {\n"
    "  %r = call i64 @imp_noinline({ptr, i64} %t) \"pony.noalloc\"\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @hop_alloc_root(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 7, ptr %p\n"
    "  %a = call i64 @imp_hop1(ptr %p) \"pony.noalloc\"\n"
    "  %b = call i64 @held_uninlined(ptr %p)\n"
    "  %c = call i64 @pre_vt(ptr %p)\n"
    "  %s0 = add i64 %a, %b\n"
    "  %s1 = add i64 %s0, %c\n"
    "  ret i64 %s1\n"
    "}\n"
    "define i64 @alloc_root(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 3, ptr %p\n"
    "  %t0 = insertvalue {ptr, i64} poison, ptr %p, 0\n"
    "  %t1 = insertvalue {ptr, i64} %t0, i64 4, 1\n"
    "  %a = call i64 @imp_noinline({ptr, i64} %t1) \"pony.noalloc\"\n"
    "  %b = call i64 @shared_helper(ptr %p)\n"
    "  %c = call i64 @addr_taken_helper(ptr %p)\n"
    "  %d = call i64 @local_noalloc_mid({ptr, i64} %t1) \"pony.noalloc\"\n"
    "  %s0 = add i64 %a, %b\n"
    "  %s1 = add i64 %s0, %c\n"
    "  %s2 = add i64 %s1, %d\n"
    "  ret i64 %s2\n"
    "}\n"
    "define i64 @target_reach_root(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 3, ptr %p\n"
    "  %t0 = insertvalue {ptr, i64} poison, ptr %p, 0\n"
    "  %t1 = insertvalue {ptr, i64} %t0, i64 4, 1\n"
    "  %e = call i64 @imp_tr_noalloc({ptr, i64} %t1) #10\n"
    "  ret i64 %e\n"
    "}\n"
    "define i64 @no_alloc_root({ptr, i64} %t) #0 {\n"
    "  %r = call i64 @clean_helper({ptr, i64} %t)\n"
    "  ret i64 %r\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "attributes #2 = { noinline \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #3 = { noinline \"pony.generated\" }\n"
    "attributes #4 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #5 = { \"pony.virtual_target\"=\"unv_vt\" "
      "\"pony.generated\" }\n"
    "attributes #6 = { noinline noduplicate noipa \"pony.held_checked\"=\"a\" "
      "\"pony.virtual_target\"=\"local_held\" \"pony.generated\" }\n"
    "attributes #7 = { noinline noduplicate noipa \"pony.held_checked\"=\"di\" "
      "\"pony.virtual_target\"=\"imp_held_decl\" \"pony.generated\" }\n"
    "attributes #8 = { \"pony.virtual_target\"=\"unv_vt_via_noalloc\" "
      "\"pony.generated\" }\n"
    "attributes #9 = { \"pony.virtual_target\"=\"unv_vt_clean\" "
      "\"pony.generated\" }\n"
    "attributes #10 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n"
    "attributes #11 = { noinline noduplicate noipa \"pony.held_checked\"=\"\" "
      "\"pony.virtual_target\"=\"held_uninlined\" \"pony.generated\" }\n"
    "attributes #12 = { noinline \"pony.virtual_target\"=\"pre_vt\" "
      "\"pony.generated\" }\n"
    "!0 = !{ptr @imp_noinline}\n"
    "!1 = !{ptr @imp_bare}\n"
    "!2 = !{null}\n"
    "!3 = !{ptr @local_held}\n"
    "!4 = !{ptr @imp_hop1}\n"
    "!5 = !{ptr @held_uninlined}\n"
    "!6 = !{ptr @pre_vt}\n"
    "!7 = !{ptr @imp_tr_noalloc}\n");
  run<pony::ResolveCheckedCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  auto* unv_ver = module->getFunction("unv_vt.noalloc_version");
  ASSERT_NE(nullptr, unv_ver);
  EXPECT_FALSE(has_alloc("unv_vt.noalloc_version"));
  EXPECT_TRUE(has_call("unv_vt.noalloc_version", "unv_vt.noalloc_version"));
  EXPECT_TRUE(has_alloc("unv_vt"));

  EXPECT_NE(nullptr, module->getFunction("unv_vt_via_noalloc.noalloc_version"));
  EXPECT_FALSE(has_alloc("unv_vt_via_noalloc.noalloc_version"));
  // HeapToStack also runs again on code that isn't checked.
  EXPECT_FALSE(has_alloc("unv_vt_via_noalloc"));
  EXPECT_EQ(nullptr, module->getFunction("unv_vt_clean.noalloc_version"));

  EXPECT_FALSE(has_alloc("alloc_root"));
  EXPECT_TRUE(has_call("alloc_root", "imp_noinline.copy"));
  EXPECT_TRUE(has_call("alloc_root", "shared_helper.noalloc_priv"));
  EXPECT_TRUE(has_call("shared_helper.noalloc_priv", "imp_bare.copy"));
  EXPECT_TRUE(has_call("shared_helper", "imp_bare"));
  EXPECT_TRUE(has_call("alloc_root", "addr_taken_helper.noalloc_priv"));
  EXPECT_TRUE(has_call("addr_taken_helper.noalloc_priv", "imp_bare.copy"));
  EXPECT_TRUE(has_call("addr_taken_helper", "imp_bare"));
  EXPECT_TRUE(has_call("local_noalloc_mid", "mid_shared.noalloc_priv"));
  EXPECT_TRUE(has_call("mid_shared.noalloc_priv", "imp_noinline.copy"));
  EXPECT_TRUE(has_call("mid_shared", "imp_noinline"));

  // Multi-hop checked copy, lazy local held fallback, and pre-existing
  // .noalloc_version all promote @hop_alloc_root without picking the
  // specialized clone.
  EXPECT_FALSE(has_alloc("hop_alloc_root"));
  EXPECT_TRUE(has_call("hop_alloc_root", "imp_hop1.copy"));
  EXPECT_TRUE(has_call("imp_hop1.copy", "imp_bare.copy"));
  EXPECT_FALSE(has_call("imp_hop1.copy", "imp_bare.copy.specialized.1"));
  EXPECT_EQ(nullptr, module->getFunction("imp_bare.copy.specialized.1"));
  auto* held_fb = module->getFunction("held_uninlined.noalloc_checked_copy");
  ASSERT_NE(nullptr, held_fb);
  EXPECT_FALSE(held_fb->hasFnAttribute(llvm::Attribute::NoIPA));
  EXPECT_FALSE(held_fb->hasFnAttribute(PONY_ATTR_VIRTUAL_TARGET));
  EXPECT_TRUE(
    has_call("hop_alloc_root", "held_uninlined.noalloc_checked_copy"));
  EXPECT_TRUE(
    module->getFunction("held_uninlined")->hasFnAttribute(
      PONY_ATTR_HELD_NOIPA));
  EXPECT_TRUE(has_call("hop_alloc_root", "pre_vt.noalloc_version"));
  EXPECT_EQ(nullptr, module->getFunction("pre_vt.noalloc_version.1"));
  EXPECT_NE(nullptr,
    module->getFunction("pre_vt.noalloc_version")->getMetadata(
      PONY_MD_NOALLOC_VERSION));

  EXPECT_TRUE(has_alloc("target_reach_root"));
  EXPECT_TRUE(has_call("target_reach_root", "imp_tr_noalloc"));
  EXPECT_TRUE(kept("target_reach_root", "imp_tr_noalloc"));
  for(const char* fn_name : {"target_reach_root", "shared_helper.noalloc_priv",
    "held_uninlined.noalloc_checked_copy", "unv_vt.noalloc_version"})
  {
    llvm::Function* fn = module->getFunction(fn_name);
    ASSERT_NE(nullptr, fn) << fn_name;
    if(std::string(fn_name) != "target_reach_root")
      EXPECT_TRUE(kept(fn_name, "tr_decl")) << fn_name;
    for(auto& inst : llvm::instructions(*fn))
      if(auto* cb = llvm::dyn_cast<llvm::CallBase>(&inst))
        EXPECT_FALSE(
          cb->getAttributes().hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE))
          << fn_name;
  }

  EXPECT_EQ(nullptr, module->getFunction("clean_helper.noalloc_priv"));
  EXPECT_TRUE(has_call("clean_helper", "imp_noinline"));
  EXPECT_TRUE(has_call("no_alloc_root", "clean_helper"));

  EXPECT_EQ(nullptr, module->getFunction("dead.copy"));
  auto* noinline_copy = module->getFunction("imp_noinline.copy");
  ASSERT_NE(nullptr, noinline_copy);
  EXPECT_EQ(nullptr, noinline_copy->getMetadata(PONY_MD_NOALLOC_CHECKED_COPY));
  EXPECT_FALSE(noinline_copy->hasFnAttribute(PONY_ATTR_CHECKED_ONLY));

  auto* imp_decl = module->getFunction("imp_held_decl");
  ASSERT_NE(nullptr, imp_decl);
  EXPECT_FALSE(imp_decl->hasFnAttribute(PONY_ATTR_HELD_CHECKED));
  EXPECT_FALSE(imp_decl->hasFnAttribute(PONY_ATTR_HELD_NOIPA));
  EXPECT_FALSE(imp_decl->hasFnAttribute(llvm::Attribute::NoInline));
  EXPECT_TRUE(imp_decl->hasFnAttribute(llvm::Attribute::NoDuplicate));
  EXPECT_TRUE(imp_decl->hasFnAttribute(llvm::Attribute::NoIPA));

  auto* local_held = module->getFunction("local_held");
  ASSERT_NE(nullptr, local_held);
  EXPECT_FALSE(local_held->hasFnAttribute(llvm::Attribute::NoInline));
  EXPECT_FALSE(local_held->hasFnAttribute(llvm::Attribute::NoDuplicate));
  EXPECT_TRUE(local_held->hasFnAttribute(llvm::Attribute::AlwaysInline));
  EXPECT_TRUE(local_held->hasFnAttribute(llvm::Attribute::NoIPA));
  EXPECT_FALSE(local_held->hasFnAttribute(PONY_ATTR_HELD_CHECKED));
  EXPECT_TRUE(local_held->hasFnAttribute(PONY_ATTR_HELD_NOIPA));

  // Minimal module with only an orphaned PONY_ATTR_TARGET_REACH_NOINLINE call
  // (no copies, versions, or held targets) still strips the temporary marker.
  parse(
    "declare void @ext_noalloc()\n"
    "define void @orphan_root() #0 {\n"
    "  call void @ext_noalloc() #1\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n");
  run<pony::ResolveCheckedCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(kept("orphan_root", "ext_noalloc"));
  for(auto& inst : llvm::instructions(*module->getFunction("orphan_root")))
    if(auto* cb = llvm::dyn_cast<llvm::CallBase>(&inst))
      EXPECT_FALSE(
        cb->getAttributes().hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE));

  // Same orphan cleanup when no local \noalloc\ function remains in the module
  // (e.g. inlined away into a non-\noalloc\ caller) while !pony.call.targets
  // marks the module as part of a \noalloc\ ThinLTO link.
  parse(
    "declare void @ext_noalloc()\n"
    "define void @orphan_non_noalloc_root() #0 {\n"
    "  call void @ext_noalloc() #1\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { \"pony.generated\" }\n"
    "attributes #1 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n"
    "!pony.call.targets = !{}\n");
  run<pony::ResolveCheckedCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(kept("orphan_non_noalloc_root", "ext_noalloc"));
  for(auto& inst :
    llvm::instructions(*module->getFunction("orphan_non_noalloc_root")))
    if(auto* cb = llvm::dyn_cast<llvm::CallBase>(&inst))
      EXPECT_FALSE(
        cb->getAttributes().hasFnAttr(PONY_ATTR_TARGET_REACH_NOINLINE));
}

TEST_F(NoAllocIRTest, ResolveCheckedCallsCopiesAndStaleTargetReach)
{
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "declare void @unknown_c_call()\n"
    "declare i64 @strlen(ptr)\n"
    "@llvm.compiler.used = appending global [28 x ptr] "
      "[ptr @iso_cyc.noalloc_version, ptr @imp_cyc.noalloc_checked_copy, "
      " ptr @pruned_self.noalloc_checked_copy, ptr @self_md_copy, "
      " ptr @stale_det.copy, ptr @stale_ni_noalloc.copy, "
      " ptr @imp_noalloc_rec.copy, ptr @imp_noalloc_trans.copy, "
      " ptr @clean_vt.copy, ptr @bad_vt.copy, "
      " ptr @imp_noalloc_devirt_na.copy, "
      " ptr @imp_noalloc_devirt_clean_vt.copy, "
      " ptr @imp_noalloc_devirt_bad_vt.copy, "
      " ptr @clean_tr_noalloc.copy, "
      " ptr @imp_noalloc_nonrec_bad_vt.copy, "
      " ptr @imp_noalloc_tr_rec_vt.copy, "
      " ptr @imp_noalloc_rec_local_bad.copy, "
      " ptr @clean_tr_vt.copy, ptr @vt_calls_na.noalloc_version, "
      " ptr @imp_noalloc_unimp_gen.copy, "
      " ptr @imp_noalloc_unimp_gen_na.copy, "
      " ptr @imp_noalloc_alloc_copy.copy, "
      " ptr @imp_noalloc_c_ffi_copy.copy, "
      " ptr @imp_noalloc_bare_ind_copy.copy, "
      " ptr @imp_noalloc_strlen_copy.copy, "
      " ptr @imp_noalloc_asm_bad.copy, "
      " ptr @imp_noalloc_asm_na.copy, "
      " ptr @imp_noalloc_asm_borrow.copy], "
      "section \"llvm.metadata\"\n"
    "@vt_calls_na_tbl = constant [1 x ptr] [ptr @vt_calls_na]\n"
    "define i64 @iso_cyc(ptr %p, i64 %n) #2 {\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "define internal i64 @iso_cyc.noalloc_version(ptr %p, i64 %n) #1 "
      "!pony.noalloc.version !0 {\n"
    "  %c = icmp eq i64 %n, 0\n"
    "  br i1 %c, label %done, label %rec\n"
    "rec:\n"
    "  %m = sub i64 %n, 1\n"
    "  %r = call i64 @iso_cyc(ptr %p, i64 %m)\n"
    "  ret i64 %r\n"
    "done:\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "declare i64 @imp_cyc(ptr, i64) #3\n"
    "define internal i64 @imp_cyc.noalloc_checked_copy(ptr %p, i64 %n) #4 "
      "!pony.noalloc.checked_copy !1 {\n"
    "  %c = icmp eq i64 %n, 0\n"
    "  br i1 %c, label %done, label %rec\n"
    "rec:\n"
    "  %m = sub i64 %n, 1\n"
    "  %r = call i64 @imp_cyc(ptr %p, i64 %m)\n"
    "  ret i64 %r\n"
    "done:\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @alloc_cyc_root(ptr %ctx, i64 %n) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 9, ptr %p\n"
    "  %r = call i64 @imp_cyc.noalloc_checked_copy(ptr %p, i64 %n)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @pruned_self(i64 %n) #2 {\n"
    "  %c = icmp eq i64 %n, 0\n"
    "  br i1 %c, label %done, label %rec\n"
    "rec:\n"
    "  %m = sub i64 %n, 1\n"
    "  %r = call i64 @pruned_self(i64 %m)\n"
    "  ret i64 %r\n"
    "done:\n"
    "  ret i64 0\n"
    "}\n"
    "define internal i64 @pruned_self.noalloc_checked_copy(i64 %n) #4 "
      "!pony.noalloc.checked_copy !2 {\n"
    "  ret i64 0\n"
    "}\n"
    "define internal i64 @self_md_copy(i64 %n) #4 "
      "!pony.noalloc.checked_copy !3 {\n"
    "  ret i64 %n\n"
    "}\n"
    "define i64 @self_md_caller(ptr %ctx) #2 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 1, ptr %p\n"
    "  %r = call i64 @self_md_copy(i64 1)\n"
    "  ret i64 %r\n"
    "}\n"
    "declare i64 @stale_det(ptr) #3\n"
    "define internal i64 @stale_det.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !4 {\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @stale_tr_root(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 4, ptr %p\n"
    "  %r = call i64 @stale_det(ptr %p) #5\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @stale_canrun_root(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 4, ptr %p\n"
    "  %r = call i64 @stale_det(ptr %p) #7\n"
    "  ret i64 %r\n"
    "}\n"
    "declare i64 @stale_ni_noalloc(ptr) #6\n"
    "define internal i64 @stale_ni_noalloc.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !5 {\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @stale_ni_noalloc_root(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 4, ptr %p\n"
    "  %r = call i64 @stale_ni_noalloc(ptr %p) #8\n"
    "  ret i64 %r\n"
    "}\n"
    "define internal void @helper_rec(ptr %p) #9 {\n"
    "  call void %p() \"pony.recorded_call\"=\"m_dyn\"\n"
    "  ret void\n"
    "}\n"
    "declare i64 @imp_noalloc_rec(ptr) #6\n"
    "define internal i64 @imp_noalloc_rec.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !6 {\n"
    "  call void %p() \"pony.recorded_call\"=\"m_dyn\"\n"
    "  ret i64 0\n"
    "}\n"
    "declare i64 @imp_noalloc_trans(ptr) #6\n"
    "define internal i64 @imp_noalloc_trans.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !7 {\n"
    "  call void @helper_rec(ptr %p)\n"
    "  ret i64 0\n"
    "}\n"
    "define i64 @alloc_rec_noalloc_root(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 5, ptr %p\n"
    "  %a = call i64 @imp_noalloc_rec(ptr %p)\n"
    "  %b = call i64 @imp_noalloc_trans(ptr %p)\n"
    "  %c = call i64 @imp_noalloc_devirt_bad_vt(ptr %p)\n"
    "  %d = call i64 @imp_noalloc_nonrec_bad_vt(ptr %p)\n"
    "  %e = call i64 @imp_noalloc_tr_rec_vt(ptr %p)\n"
    "  %f = call i64 @imp_noalloc_rec_local_bad(ptr %p)\n"
    "  %g = call i64 @imp_noalloc_unimp_gen(ptr %p)\n"
    "  %h = call i64 @imp_noalloc_alloc_copy(ptr %ctx, ptr %p)\n"
    "  %i = call i64 @imp_noalloc_c_ffi_copy(ptr %p)\n"
    "  %j = call i64 @imp_noalloc_bare_ind_copy(ptr %p)\n"
    "  %k = call i64 @imp_noalloc_asm_bad(ptr %p)\n"
    "  %s0 = add i64 %a, %b\n"
    "  %s1 = add i64 %s0, %c\n"
    "  %s2 = add i64 %s1, %d\n"
    "  %s3 = add i64 %s2, %e\n"
    "  %s4 = add i64 %s3, %f\n"
    "  %s5 = add i64 %s4, %g\n"
    "  %s6 = add i64 %s5, %h\n"
    "  %s7 = add i64 %s6, %i\n"
    "  %s8 = add i64 %s7, %j\n"
    "  %r = add i64 %s8, %k\n"
    "  ret i64 %r\n"
    "}\n"
    "declare i64 @imp_noalloc_asm_bad(ptr) #6\n"
    "define internal i64 @imp_noalloc_asm_bad.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !25 {\n"
    "  call void asm sideeffect \"\", \"\"()\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "declare i64 @imp_noalloc_asm_na(ptr) #6\n"
    "define internal i64 @imp_noalloc_asm_na.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !26 {\n"
    "  call void asm sideeffect \"\", \"\"() \"pony.noalloc\"\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "declare i64 @imp_noalloc_asm_borrow(ptr) #6\n"
    "define internal i64 @imp_noalloc_asm_borrow.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !27 {\n"
    "  %q = call ptr asm sideeffect \"\", \"=r,0\"(ptr null) "
      "\"pony.gc.borrow\"\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "declare void @unimp_gen_helper() #9\n"
    "declare i64 @imp_noalloc_unimp_gen(ptr) #6\n"
    "define internal i64 @imp_noalloc_unimp_gen.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !19 {\n"
    "  call void @unimp_gen_helper()\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "declare i64 @imp_noalloc_unimp_gen_na(ptr) #6\n"
    "define internal i64 @imp_noalloc_unimp_gen_na.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !20 {\n"
    "  call void @unimp_gen_helper() \"pony.noalloc\"\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "declare i64 @imp_noalloc_alloc_copy(ptr, ptr) #6\n"
    "@kept = global ptr null\n"
    "define internal i64 @imp_noalloc_alloc_copy.copy(ptr %ctx, ptr %p) #4 "
      "!pony.noalloc.checked_copy !21 {\n"
    "  %q = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store ptr %q, ptr @kept\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "declare i64 @imp_noalloc_c_ffi_copy(ptr) #6\n"
    "define internal i64 @imp_noalloc_c_ffi_copy.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !22 {\n"
    "  call void @unknown_c_call()\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "declare i64 @imp_noalloc_bare_ind_copy(ptr) #6\n"
    "define internal i64 @imp_noalloc_bare_ind_copy.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !23 {\n"
    "  call void %p()\n"
    "  ret i64 0\n"
    "}\n"
    "declare i64 @imp_noalloc_strlen_copy(ptr) #6\n"
    "define internal i64 @imp_noalloc_strlen_copy.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !24 {\n"
    "  %n = call i64 @strlen(ptr null)\n"
    "  %v = load i64, ptr %p\n"
    "  %r = add i64 %n, %v\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @na_target(ptr %p) #6 {\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "declare i64 @clean_vt(ptr) #3\n"
    "define internal i64 @clean_vt.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !8 {\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "declare i64 @bad_vt(ptr) #3\n"
    "define internal i64 @bad_vt.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !9 {\n"
    "  call void %p() \"pony.recorded_call\"=\"m_dyn\"\n"
    "  ret i64 0\n"
    "}\n"
    "declare i64 @imp_noalloc_devirt_na(ptr) #6\n"
    "define internal i64 @imp_noalloc_devirt_na.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !10 {\n"
    "  %v = call i64 @na_target(ptr %p) \"pony.recorded_call\"=\"m_na\"\n"
    "  ret i64 %v\n"
    "}\n"
    "declare i64 @imp_noalloc_devirt_clean_vt(ptr) #6\n"
    "define internal i64 @imp_noalloc_devirt_clean_vt.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !11 {\n"
    "  %v = call i64 @clean_vt(ptr %p) \"pony.recorded_call\"=\"m_vt\"\n"
    "  ret i64 %v\n"
    "}\n"
    "declare i64 @imp_noalloc_devirt_bad_vt(ptr) #6\n"
    "define internal i64 @imp_noalloc_devirt_bad_vt.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !12 {\n"
    "  %v = call i64 @bad_vt(ptr %p) \"pony.recorded_call\"=\"m_vt\"\n"
    "  ret i64 %v\n"
    "}\n"
    "declare i64 @imp_noalloc_nonrec_bad_vt(ptr) #6\n"
    "define internal i64 @imp_noalloc_nonrec_bad_vt.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !14 {\n"
    "  %v = call i64 @bad_vt(ptr %p)\n"
    "  ret i64 %v\n"
    "}\n"
    "declare i64 @clean_tr_vt(ptr) #9\n"
    "define internal i64 @clean_tr_vt.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !17 {\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "declare i64 @imp_noalloc_tr_rec_vt(ptr) #6\n"
    "define internal i64 @imp_noalloc_tr_rec_vt.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !15 {\n"
    "  %v = call i64 @clean_tr_vt(ptr %p) #10\n"
    "  ret i64 %v\n"
    "}\n"
    "define internal i64 @local_nonvt_bad(ptr %p) #9 {\n"
    "  call void %p() \"pony.recorded_call\"=\"m_dyn\"\n"
    "  ret i64 0\n"
    "}\n"
    "declare i64 @imp_noalloc_rec_local_bad(ptr) #6\n"
    "define internal i64 @imp_noalloc_rec_local_bad.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !16 {\n"
    "  %v = call i64 @local_nonvt_bad(ptr %p) \"pony.recorded_call\"=\"m_l\"\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @alloc_devirt_clean_root(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 6, ptr %p\n"
    "  %a = call i64 @imp_noalloc_devirt_na(ptr %p)\n"
    "  %b = call i64 @imp_noalloc_devirt_clean_vt(ptr %p)\n"
    "  %c = call i64 @imp_noalloc_unimp_gen_na(ptr %p)\n"
    "  %d = call i64 @imp_noalloc_strlen_copy(ptr %p)\n"
    "  %e = call i64 @imp_noalloc_asm_na(ptr %p)\n"
    "  %f = call i64 @imp_noalloc_asm_borrow(ptr %p)\n"
    "  %s0 = add i64 %a, %b\n"
    "  %s1 = add i64 %s0, %c\n"
    "  %s2 = add i64 %s1, %d\n"
    "  %s3 = add i64 %s2, %e\n"
    "  %r = add i64 %s3, %f\n"
    "  ret i64 %r\n"
    "}\n"
    "declare i64 @clean_tr_noalloc(ptr) #0\n"
    "define internal i64 @clean_tr_noalloc.copy(ptr %p) #4 "
      "!pony.noalloc.checked_copy !13 {\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @stale_clean_tr_root(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 7, ptr %p\n"
    "  %r = call i64 @clean_tr_noalloc(ptr %p) #8\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @vt_calls_na(ptr %p) #11 {\n"
    "  %r = call i64 @na_target(ptr %p)\n"
    "  ret i64 %r\n"
    "}\n"
    "define internal i64 @vt_calls_na.noalloc_version(ptr %p) #1 "
      "!pony.noalloc.version !18 {\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @stale_vt_wrap_root(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 8, ptr %p\n"
    "  %r = call i64 @vt_calls_na(ptr %p) #7\n"
    "  ret i64 %r\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { noinline \"pony.generated\" }\n"
    "attributes #2 = { noinline \"pony.virtual_target\"=\"vt\" "
      "\"pony.generated\" }\n"
    "attributes #3 = { noinline \"pony.generated\" }\n"
    "attributes #4 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #5 = { noinline \"pony.target_reach_noinline\" }\n"
    "attributes #6 = { noinline \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #7 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" \"pony.can_run_noalloc\" }\n"
    "attributes #8 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" }\n"
    "attributes #9 = { \"pony.generated\" }\n"
    "attributes #10 = { noinline \"pony.target_reach_noinline\" "
      "\"pony.noalloc\" \"pony.recorded_call\"=\"m_tr\" }\n"
    "attributes #11 = { \"pony.virtual_target\"=\"vt_na\" "
      "\"pony.generated\" }\n"
    "!0 = !{ptr @iso_cyc}\n"
    "!1 = !{ptr @imp_cyc}\n"
    "!2 = !{ptr @pruned_self}\n"
    "!3 = !{ptr @self_md_copy}\n"
    "!4 = !{ptr @stale_det}\n"
    "!5 = !{ptr @stale_ni_noalloc}\n"
    "!6 = !{ptr @imp_noalloc_rec}\n"
    "!7 = !{ptr @imp_noalloc_trans}\n"
    "!8 = !{ptr @clean_vt}\n"
    "!9 = !{ptr @bad_vt}\n"
    "!10 = !{ptr @imp_noalloc_devirt_na}\n"
    "!11 = !{ptr @imp_noalloc_devirt_clean_vt}\n"
    "!12 = !{ptr @imp_noalloc_devirt_bad_vt}\n"
    "!13 = !{ptr @clean_tr_noalloc}\n"
    "!14 = !{ptr @imp_noalloc_nonrec_bad_vt}\n"
    "!15 = !{ptr @imp_noalloc_tr_rec_vt}\n"
    "!16 = !{ptr @imp_noalloc_rec_local_bad}\n"
    "!17 = !{ptr @clean_tr_vt}\n"
    "!18 = !{ptr @vt_calls_na}\n"
    "!19 = !{ptr @imp_noalloc_unimp_gen}\n"
    "!20 = !{ptr @imp_noalloc_unimp_gen_na}\n"
    "!21 = !{ptr @imp_noalloc_alloc_copy}\n"
    "!22 = !{ptr @imp_noalloc_c_ffi_copy}\n"
    "!23 = !{ptr @imp_noalloc_bare_ind_copy}\n"
    "!24 = !{ptr @imp_noalloc_strlen_copy}\n"
    "!25 = !{ptr @imp_noalloc_asm_bad}\n"
    "!26 = !{ptr @imp_noalloc_asm_na}\n"
    "!27 = !{ptr @imp_noalloc_asm_borrow}\n");
  run<pony::ResolveCheckedCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  EXPECT_TRUE(has_call("iso_cyc.noalloc_version",
    "iso_cyc.noalloc_version"));
  EXPECT_FALSE(has_call("iso_cyc.noalloc_version", "iso_cyc"));

  EXPECT_TRUE(has_call("imp_cyc.noalloc_checked_copy",
    "imp_cyc.noalloc_checked_copy"));
  EXPECT_FALSE(has_call("imp_cyc.noalloc_checked_copy", "imp_cyc"));

  EXPECT_FALSE(has_alloc("alloc_cyc_root"));
  EXPECT_EQ(nullptr, module->getFunction("pruned_self.noalloc_checked_copy"));
  EXPECT_EQ(nullptr, module->getFunction("pruned_self.noalloc_version"));
  EXPECT_EQ(nullptr, module->getFunction("self_md_caller.noalloc_version"));
  EXPECT_TRUE(has_call("self_md_caller", "self_md_copy"));

  EXPECT_TRUE(has_call("stale_tr_root", "stale_det.copy"));
  EXPECT_FALSE(has_call("stale_tr_root", "stale_det"));
  EXPECT_FALSE(has_alloc("stale_tr_root"));
  EXPECT_FALSE(kept("stale_tr_root", "stale_det.copy"));

  EXPECT_TRUE(has_call("stale_canrun_root", "stale_det.copy"));
  EXPECT_FALSE(has_call("stale_canrun_root", "stale_det"));
  EXPECT_FALSE(has_alloc("stale_canrun_root"));
  EXPECT_FALSE(kept("stale_canrun_root", "stale_det.copy"));

  EXPECT_TRUE(has_call("stale_ni_noalloc_root", "stale_ni_noalloc.copy"));
  EXPECT_FALSE(has_call("stale_ni_noalloc_root", "stale_ni_noalloc"));
  EXPECT_FALSE(has_alloc("stale_ni_noalloc_root"));
  EXPECT_FALSE(kept("stale_ni_noalloc_root", "stale_ni_noalloc.copy"));

  // Calls to \noalloc\ functions whose checked copies expose a call
  // NoAllocCheck records or rejects must not be redirected; calls whose copies
  // reach none of those must.
  EXPECT_TRUE(has_call("alloc_rec_noalloc_root", "imp_noalloc_rec"));
  EXPECT_TRUE(has_call("alloc_rec_noalloc_root", "imp_noalloc_trans"));
  EXPECT_TRUE(
    has_call("alloc_rec_noalloc_root", "imp_noalloc_devirt_bad_vt"));
  EXPECT_TRUE(
    has_call("alloc_rec_noalloc_root", "imp_noalloc_nonrec_bad_vt"));
  EXPECT_TRUE(has_call("alloc_rec_noalloc_root", "imp_noalloc_tr_rec_vt"));
  EXPECT_TRUE(
    has_call("alloc_rec_noalloc_root", "imp_noalloc_rec_local_bad"));
  EXPECT_TRUE(has_call("alloc_rec_noalloc_root", "imp_noalloc_unimp_gen"));
  EXPECT_TRUE(has_call("alloc_rec_noalloc_root", "imp_noalloc_alloc_copy"));
  EXPECT_TRUE(has_call("alloc_rec_noalloc_root", "imp_noalloc_c_ffi_copy"));
  EXPECT_TRUE(
    has_call("alloc_rec_noalloc_root", "imp_noalloc_bare_ind_copy"));
  EXPECT_TRUE(has_call("alloc_rec_noalloc_root", "imp_noalloc_asm_bad"));
  EXPECT_EQ(nullptr, module->getFunction("imp_noalloc_rec.copy"));
  EXPECT_EQ(nullptr, module->getFunction("imp_noalloc_trans.copy"));
  EXPECT_EQ(nullptr, module->getFunction("imp_noalloc_devirt_bad_vt.copy"));
  EXPECT_EQ(nullptr, module->getFunction("imp_noalloc_nonrec_bad_vt.copy"));
  EXPECT_EQ(nullptr, module->getFunction("imp_noalloc_tr_rec_vt.copy"));
  EXPECT_EQ(nullptr, module->getFunction("imp_noalloc_rec_local_bad.copy"));
  EXPECT_EQ(nullptr, module->getFunction("imp_noalloc_unimp_gen.copy"));
  EXPECT_EQ(nullptr, module->getFunction("imp_noalloc_alloc_copy.copy"));
  EXPECT_EQ(nullptr, module->getFunction("imp_noalloc_c_ffi_copy.copy"));
  EXPECT_EQ(nullptr, module->getFunction("imp_noalloc_bare_ind_copy.copy"));
  EXPECT_EQ(nullptr, module->getFunction("imp_noalloc_asm_bad.copy"));

  EXPECT_TRUE(
    has_call("alloc_devirt_clean_root", "imp_noalloc_devirt_na.copy"));
  EXPECT_TRUE(
    has_call("alloc_devirt_clean_root", "imp_noalloc_devirt_clean_vt.copy"));
  EXPECT_TRUE(
    has_call("alloc_devirt_clean_root", "imp_noalloc_unimp_gen_na.copy"));
  EXPECT_TRUE(
    has_call("alloc_devirt_clean_root", "imp_noalloc_strlen_copy.copy"));
  EXPECT_TRUE(
    has_call("alloc_devirt_clean_root", "imp_noalloc_asm_na.copy"));
  EXPECT_TRUE(
    has_call("alloc_devirt_clean_root", "imp_noalloc_asm_borrow.copy"));
  EXPECT_TRUE(has_call("imp_noalloc_devirt_clean_vt.copy", "clean_vt.copy"));
  EXPECT_FALSE(has_alloc("alloc_devirt_clean_root"));

  EXPECT_TRUE(has_call("stale_clean_tr_root", "clean_tr_noalloc.copy"));
  EXPECT_FALSE(has_call("stale_clean_tr_root", "clean_tr_noalloc"));
  EXPECT_FALSE(has_alloc("stale_clean_tr_root"));
  EXPECT_FALSE(kept("stale_clean_tr_root", "clean_tr_noalloc.copy"));

  EXPECT_TRUE(has_call("stale_vt_wrap_root", "vt_calls_na.noalloc_version"));
  EXPECT_FALSE(has_call("stale_vt_wrap_root", "vt_calls_na"));
  EXPECT_FALSE(has_alloc("stale_vt_wrap_root"));
  EXPECT_FALSE(kept("stale_vt_wrap_root", "vt_calls_na.noalloc_version"));
}

TEST_F(NoAllocIRTest, ResolveCheckedCallsInspectsExposedNoAllocCopies)
{
  // Part 1: Mixed module with imported \noalloc\ copies that expose a recorded
  // call alongside redirectable copies, local versioned/held targets, and
  // non-inspectable targets.
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "declare void @ponyint_gc_native_store(ptr, ptr)\n"
    "@sink = global ptr null\n"
    "@llvm.compiler.used = appending global [24 x ptr] ["
      "ptr @imp_peek.copy, ptr @imp_tuple.copy, ptr @imp_chain1.copy, "
      "ptr @imp_clean.copy, ptr @imp_hop1.copy, ptr @imp_hop2.copy, "
      "ptr @imp_holder_init.copy, ptr @imp_dispatch.copy, "
      "ptr @imp_calls_vt.copy, ptr @local_vt.noalloc_version, "
      "ptr @imp_non_na.copy, ptr @imp_calls_non_na.copy, "
      "ptr @imp_cap_store.copy, ptr @imp_cap_ret.copy, "
      "ptr @imp_cap_native.copy, ptr @imp_cap_ind.copy, "
      "ptr @imp_ffi.copy, ptr @imp_noipa_exp.copy, ptr @imp_noipa_clean.copy, "
      "ptr @imp_nogen.copy, ptr @imp_weak.copy, ptr @imp_calls_held.copy, "
      "ptr @local_held.noalloc_unchecked, ptr @vt_tbl], "
      "section \"llvm.metadata\"\n"
    "@vt_tbl = constant [1 x ptr] [ptr @local_vt]\n"
    // 1. Scalar + null/tag-bit checks + recorded call.
    "declare i64 @imp_peek(ptr, ptr) #1\n"
    "define internal i64 @imp_peek.copy(ptr %p, ptr %fn) #2 "
      "!pony.noalloc.checked_copy !0 {\n"
    "  %z = icmp eq ptr %p, null\n"
    "  %t = icmp slt ptr %p, null\n"
    "  %v = load i64, ptr %p\n"
    "  %r = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  %b = or i1 %z, %t\n"
    "  %e = zext i1 %b to i64\n"
    "  %s = add i64 %v, %r\n"
    "  %o = add i64 %s, %e\n"
    "  ret i64 %o\n"
    "}\n"
    "define i64 @scalar_caller(ptr %ctx, ptr %fn) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 5, ptr %p\n"
    "  %r = call i64 @imp_peek(ptr %p, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    // 2. Tuple aggregate containing new object.
    "declare i64 @imp_tuple({ ptr, i64 }, ptr) #1\n"
    "define internal i64 @imp_tuple.copy({ ptr, i64 } %tup, ptr %fn) #2 "
      "!pony.noalloc.checked_copy !1 {\n"
    "  %p = extractvalue { ptr, i64 } %tup, 0\n"
    "  %k = extractvalue { ptr, i64 } %tup, 1\n"
    "  %v = load i64, ptr %p\n"
    "  %r = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  %s = add i64 %v, %k\n"
    "  %o = add i64 %s, %r\n"
    "  ret i64 %o\n"
    "}\n"
    "define i64 @tuple_caller(ptr %ctx, ptr %fn) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 7, ptr %p\n"
    "  %t0 = insertvalue { ptr, i64 } poison, ptr %p, 0\n"
    "  %t1 = insertvalue { ptr, i64 } %t0, i64 3, 1\n"
    "  %r = call i64 @imp_tuple({ ptr, i64 } %t1, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    // 3. Shared local helper (reachable from unchecked code) calling a
    // recorded-call copy that calls a clean copy.
    "declare i64 @imp_clean(ptr) #1\n"
    "define internal i64 @imp_clean.copy(ptr %p) #2 "
      "!pony.noalloc.checked_copy !3 {\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "declare i64 @imp_chain1(ptr, ptr) #1\n"
    "define internal i64 @imp_chain1.copy(ptr %p, ptr %fn) #2 "
      "!pony.noalloc.checked_copy !2 {\n"
    "  %a = call i64 @imp_clean(ptr %p)\n"
    "  %b = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  %s = add i64 %a, %b\n"
    "  ret i64 %s\n"
    "}\n"
    "define internal i64 @shared_helper(ptr %ctx, ptr %fn) #3 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 9, ptr %p\n"
    "  %r = call i64 @imp_chain1(ptr %p, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @checked_uses_shared(ptr %ctx, ptr %fn) #0 {\n"
    "  %r = call i64 @shared_helper(ptr %ctx, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @unchecked_uses_shared(ptr %ctx, ptr %fn) #3 {\n"
    "  %r = call i64 @shared_helper(ptr %ctx, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    // 4. 2-hop acyclic chain with an intervening local helper allocating a
    // holder initialized by an imported non-\noalloc\ constructor. chain_root
    // precedes local_mid so promoting %box1 requires visiting local_mid first
    // after imp_holder_init is redirected.
    "declare void @imp_holder_init(ptr) #3\n"
    "define internal void @imp_holder_init.copy(ptr %p) #9 "
      "!pony.noalloc.checked_copy !17 {\n"
    "  store i64 0, ptr %p\n"
    "  ret void\n"
    "}\n"
    "declare i64 @imp_hop1(ptr, ptr, ptr) #1\n"
    "declare i64 @imp_hop2(ptr, ptr) #1\n"
    "define i64 @chain_root(ptr %ctx, ptr %fn) #0 {\n"
    "  %box1 = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 11, ptr %box1\n"
    "  %r = call i64 @imp_hop1(ptr %ctx, ptr %box1, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    "define internal i64 @imp_hop1.copy(ptr %ctx, ptr %box1, ptr %fn) #2 "
      "!pony.noalloc.checked_copy !4 {\n"
    "  %a = call i64 @local_mid(ptr %ctx, ptr %box1, ptr %fn)\n"
    "  %b = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  %s = add i64 %a, %b\n"
    "  ret i64 %s\n"
    "}\n"
    "define i64 @local_mid(ptr %ctx, ptr %box1, ptr %fn) #0 {\n"
    "  %h = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @imp_holder_init(ptr %h) \"pony.newcall\"\n"
    "  store ptr %box1, ptr %h\n"
    "  %inner = load ptr, ptr %h\n"
    "  %r = call i64 @imp_hop2(ptr %inner, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    "define internal i64 @imp_hop2.copy(ptr %inner, ptr %fn) #2 "
      "!pony.noalloc.checked_copy !5 {\n"
    "  %v = load i64, ptr %inner\n"
    "  %r = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  %s = add i64 %v, %r\n"
    "  ret i64 %s\n"
    "}\n"
    // 4b. Mutual call cycle between local helpers through a single
    // recorded-call copy: each helper allocates both a holder for its incoming
    // parameter and a new object passed back into the cycle, so whichever
    // helper is visited first cannot promote its outgoing object until the
    // other promotes its holder.
    "declare i64 @imp_dispatch(i64, ptr, ptr, ptr) #1\n"
    "define i64 @cyc_root(ptr %ctx, ptr %fn) #0 {\n"
    "  %b0 = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 21, ptr %b0\n"
    "  %r = call i64 @imp_dispatch(i64 1, ptr %ctx, ptr %b0, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @cyc_mid1(ptr %ctx, ptr %p, ptr %fn) #0 {\n"
    "  %h1 = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @imp_holder_init(ptr %h1) \"pony.newcall\"\n"
    "  store ptr %p, ptr %h1\n"
    "  %v1 = load ptr, ptr %h1\n"
    "  %x1 = load i64, ptr %v1\n"
    "  %b1 = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 22, ptr %b1\n"
    "  %r = call i64 @imp_dispatch(i64 1, ptr %ctx, ptr %b1, ptr %fn)\n"
    "  %s = add i64 %x1, %r\n"
    "  ret i64 %s\n"
    "}\n"
    "define i64 @cyc_mid2(ptr %ctx, ptr %p, ptr %fn) #0 {\n"
    "  %h2 = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void @imp_holder_init(ptr %h2) \"pony.newcall\"\n"
    "  store ptr %p, ptr %h2\n"
    "  %v2 = load ptr, ptr %h2\n"
    "  %x2 = load i64, ptr %v2\n"
    "  %b2 = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 23, ptr %b2\n"
    "  %r = call i64 @imp_dispatch(i64 2, ptr %ctx, ptr %b2, ptr %fn)\n"
    "  %s = add i64 %x2, %r\n"
    "  ret i64 %s\n"
    "}\n"
    "define internal i64 @imp_dispatch.copy(i64 %tag, ptr %ctx, ptr %p, "
      "ptr %fn) #2 !pony.noalloc.checked_copy !18 {\n"
    "  switch i64 %tag, label %leaf [i64 1, label %step2 i64 2, label %step1]\n"
    "step2:\n"
    "  %r2 = call i64 @cyc_mid2(ptr %ctx, ptr %p, ptr %fn)\n"
    "  ret i64 %r2\n"
    "step1:\n"
    "  %r1 = call i64 @cyc_mid1(ptr %ctx, ptr %p, ptr %fn)\n"
    "  ret i64 %r1\n"
    "leaf:\n"
    "  %v = load i64, ptr %p\n"
    "  %r = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  %s = add i64 %v, %r\n"
    "  ret i64 %s\n"
    "}\n"
    // 5. Through a recorded-call copy calling a local PONY_MD_NOALLOC_VERSION
    // target, HeapToStack must inspect @local_vt (which stores %p to @sink),
    // not @local_vt.noalloc_version, keeping %p on the heap.
    "define i64 @local_vt(ptr %p) #4 {\n"
    "  store ptr %p, ptr @sink\n"
    "  ret i64 1\n"
    "}\n"
    "define internal i64 @local_vt.noalloc_version(ptr %p) #3 "
      "!pony.noalloc.version !7 {\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "declare i64 @imp_calls_vt(ptr, ptr) #1\n"
    "define internal i64 @imp_calls_vt.copy(ptr %p, ptr %fn) #2 "
      "!pony.noalloc.checked_copy !6 {\n"
    "  %a = call i64 @local_vt(ptr %p)\n"
    "  %b = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  %s = add i64 %a, %b\n"
    "  ret i64 %s\n"
    "}\n"
    "define i64 @vt_version_caller(ptr %ctx, ptr %fn) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 13, ptr %p\n"
    "  %r = call i64 @imp_calls_vt(ptr %p, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    "declare i64 @imp_non_na(ptr) #3\n"
    "define internal i64 @imp_non_na.copy(ptr %p) #2 "
      "!pony.noalloc.checked_copy !22 {\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "declare i64 @imp_calls_non_na(ptr, ptr) #1\n"
    "define internal i64 @imp_calls_non_na.copy(ptr %p, ptr %fn) #2 "
      "!pony.noalloc.checked_copy !23 {\n"
    "  %a = call i64 @imp_non_na(ptr %p)\n"
    "  %b = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  %s = add i64 %a, %b\n"
    "  ret i64 %s\n"
    "}\n"
    "define i64 @non_na_import_caller(ptr %ctx, ptr %fn) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 15, ptr %p\n"
    "  %r = call i64 @imp_calls_non_na(ptr %p, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    // 6. Negative capturing cases (store, return, native store, indirect call).
    // Include an unlisted specialized clone before imp_cap_store.copy to verify
    // llvm.compiler.used filtering ignores non-canonical clones.
    "declare i64 @imp_cap_store(ptr, ptr) #1\n"
    "define internal i64 @imp_cap_store.copy.specialized.1(ptr %p, ptr %fn) "
      "#2 !pony.noalloc.checked_copy !8 {\n"
    "  ret i64 0\n"
    "}\n"
    "define internal i64 @imp_cap_store.copy(ptr %p, ptr %fn) #2 "
      "!pony.noalloc.checked_copy !8 {\n"
    "  store ptr %p, ptr @sink\n"
    "  %r = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @cap_store_caller(ptr %ctx, ptr %fn) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  %r = call i64 @imp_cap_store(ptr %p, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    "declare ptr @imp_cap_ret(ptr, ptr) #1\n"
    "define internal ptr @imp_cap_ret.copy(ptr %p, ptr %fn) #2 "
      "!pony.noalloc.checked_copy !9 {\n"
    "  %r = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  ret ptr %p\n"
    "}\n"
    "define ptr @cap_ret_caller(ptr %ctx, ptr %fn) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  %r = call ptr @imp_cap_ret(ptr %p, ptr %fn)\n"
    "  ret ptr %r\n"
    "}\n"
    "declare i64 @imp_cap_native(ptr, ptr, ptr) #1\n"
    "define internal i64 @imp_cap_native.copy(ptr %ctx, ptr %p, ptr %fn) #2 "
      "!pony.noalloc.checked_copy !10 {\n"
    "  call void @ponyint_gc_native_store(ptr %ctx, ptr %p)\n"
    "  %r = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @cap_native_caller(ptr %ctx, ptr %fn) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  %r = call i64 @imp_cap_native(ptr %ctx, ptr %p, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    "declare i64 @imp_cap_ind(ptr, ptr) #1\n"
    "define internal i64 @imp_cap_ind.copy(ptr %p, ptr %fn) #2 "
      "!pony.noalloc.checked_copy !11 {\n"
    "  %r = call i64 %fn(ptr %p) \"pony.recorded_call\"=\"m\"\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @cap_ind_caller(ptr %ctx, ptr %fn) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  %r = call i64 @imp_cap_ind(ptr %p, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    // 7. Non-inspectable imported \noalloc\ targets (needs_ffi, noipa with or
    // without a recorded call, missing pony.generated, extern_weak).
    "declare i64 @imp_ffi(ptr, ptr) #5\n"
    "define internal i64 @imp_ffi.copy(ptr %p, ptr %fn) #2 "
      "!pony.noalloc.checked_copy !12 {\n"
    "  %v = load i64, ptr %p\n"
    "  %r = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  %s = add i64 %v, %r\n"
    "  ret i64 %s\n"
    "}\n"
    "define i64 @ffi_caller(ptr %ctx, ptr %fn) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  %r = call i64 @imp_ffi(ptr %p, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    "declare i64 @imp_noipa_exp(ptr, ptr) #6\n"
    "define internal i64 @imp_noipa_exp.copy(ptr %p, ptr %fn) #2 "
      "!pony.noalloc.checked_copy !13 {\n"
    "  %v = load i64, ptr %p\n"
    "  %r = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  %s = add i64 %v, %r\n"
    "  ret i64 %s\n"
    "}\n"
    "define i64 @noipa_exp_caller(ptr %ctx, ptr %fn) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  %r = call i64 @imp_noipa_exp(ptr %p, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    "declare i64 @imp_noipa_clean(ptr) #6\n"
    "define internal i64 @imp_noipa_clean.copy(ptr %p) #2 "
      "!pony.noalloc.checked_copy !14 {\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @noipa_clean_caller(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  %r = call i64 @imp_noipa_clean(ptr %p)\n"
    "  ret i64 %r\n"
    "}\n"
    "declare i64 @imp_nogen(ptr, ptr) #7\n"
    "define internal i64 @imp_nogen.copy(ptr %p, ptr %fn) #2 "
      "!pony.noalloc.checked_copy !15 {\n"
    "  %v = load i64, ptr %p\n"
    "  %r = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  %s = add i64 %v, %r\n"
    "  ret i64 %s\n"
    "}\n"
    "define i64 @nogen_caller(ptr %ctx, ptr %fn) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  %r = call i64 @imp_nogen(ptr %p, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    "declare extern_weak i64 @imp_weak(ptr, ptr) #1\n"
    "define internal i64 @imp_weak.copy(ptr %p, ptr %fn) #2 "
      "!pony.noalloc.checked_copy !19 {\n"
    "  %v = load i64, ptr %p\n"
    "  %r = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  %s = add i64 %v, %r\n"
    "  ret i64 %s\n"
    "}\n"
    "define i64 @weak_caller(ptr %ctx, ptr %fn) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  %r = call i64 @imp_weak(ptr %p, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    // 8. NoIPA isolation on local_held across unchecked callers, imported
    // \noalloc\ copies that expose a recorded call, and local pony.needs_ffi
    // callers.
    "define i64 @local_held(ptr %p) #8 {\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "define internal i64 @local_held.noalloc_unchecked(ptr %p) #3 "
      "!pony.noalloc.unchecked !16 {\n"
    "  store ptr %p, ptr @sink\n"
    "  ret i64 0\n"
    "}\n"
    "declare i64 @imp_calls_held(ptr, ptr) #1\n"
    "define internal i64 @imp_calls_held.copy(ptr %p, ptr %fn) #2 "
      "!pony.noalloc.checked_copy !20 {\n"
    "  %a = call i64 @local_held(ptr %p)\n"
    "  %b = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  %s = add i64 %a, %b\n"
    "  ret i64 %s\n"
    "}\n"
    "define i64 @checked_held_caller(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 17, ptr %p\n"
    "  %r = call i64 @local_held(ptr %p)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @unchecked_held_caller(ptr %ctx) #3 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 19, ptr %p\n"
    "  %r = call i64 @local_held(ptr %p)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @held_via_exposed_caller(ptr %ctx, ptr %fn) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 23, ptr %p\n"
    "  %r = call i64 @imp_calls_held(ptr %p, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    "define internal i64 @ffi_held_caller(ptr %ctx) #5 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 29, ptr %p\n"
    "  %r = call i64 @local_held(ptr %p)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @keep_ffi_held(ptr %ctx) #3 {\n"
    "  %r = call i64 @ffi_held_caller(ptr %ctx)\n"
    "  ret i64 %r\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { noinline \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #2 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #3 = { \"pony.generated\" }\n"
    "attributes #4 = { noinline \"pony.virtual_target\"=\"vt\" "
      "\"pony.generated\" }\n"
    "attributes #5 = { noinline \"pony.noalloc\" \"pony.needs_ffi\" "
      "\"pony.generated\" }\n"
    "attributes #6 = { noinline noipa \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #7 = { noinline \"pony.noalloc\" }\n"
    "attributes #8 = { noinline noduplicate noipa \"pony.held_checked\"=\"\" "
      "\"pony.virtual_target\"=\"held\" \"pony.generated\" }\n"
    "attributes #9 = { \"pony.checked_only\" \"pony.generated\" }\n"
    "!0 = !{ptr @imp_peek}\n"
    "!1 = !{ptr @imp_tuple}\n"
    "!2 = !{ptr @imp_chain1}\n"
    "!3 = !{ptr @imp_clean}\n"
    "!4 = !{ptr @imp_hop1}\n"
    "!5 = !{ptr @imp_hop2}\n"
    "!6 = !{ptr @imp_calls_vt}\n"
    "!7 = !{ptr @local_vt}\n"
    "!8 = !{ptr @imp_cap_store}\n"
    "!9 = !{ptr @imp_cap_ret}\n"
    "!10 = !{ptr @imp_cap_native}\n"
    "!11 = !{ptr @imp_cap_ind}\n"
    "!12 = !{ptr @imp_ffi}\n"
    "!13 = !{ptr @imp_noipa_exp}\n"
    "!14 = !{ptr @imp_noipa_clean}\n"
    "!15 = !{ptr @imp_nogen}\n"
    "!16 = !{ptr @local_held}\n"
    "!17 = !{ptr @imp_holder_init}\n"
    "!18 = !{ptr @imp_dispatch}\n"
    "!19 = !{ptr @imp_weak}\n"
    "!20 = !{ptr @imp_calls_held}\n"
    "!22 = !{ptr @imp_non_na}\n"
    "!23 = !{ptr @imp_calls_non_na}\n");
  run<pony::ResolveCheckedCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));

  // Calls stay on imported declarations and unredirected copies are removed.
  EXPECT_TRUE(has_call("scalar_caller", "imp_peek"));
  EXPECT_EQ(nullptr, module->getFunction("imp_peek.copy"));
  EXPECT_FALSE(has_alloc("scalar_caller"));

  EXPECT_TRUE(has_call("tuple_caller", "imp_tuple"));
  EXPECT_EQ(nullptr, module->getFunction("imp_tuple.copy"));
  EXPECT_FALSE(has_alloc("tuple_caller"));

  EXPECT_TRUE(has_call("shared_helper", "imp_chain1"));
  EXPECT_EQ(nullptr, module->getFunction("imp_chain1.copy"));
  EXPECT_EQ(nullptr, module->getFunction("imp_clean.copy"));
  EXPECT_FALSE(has_alloc("shared_helper"));

  EXPECT_TRUE(has_call("chain_root", "imp_hop1"));
  EXPECT_EQ(nullptr, module->getFunction("imp_hop1.copy"));
  EXPECT_EQ(nullptr, module->getFunction("imp_hop2.copy"));
  EXPECT_FALSE(has_alloc("chain_root"));
  EXPECT_FALSE(has_alloc("local_mid"));

  EXPECT_TRUE(has_call("cyc_root", "imp_dispatch"));
  EXPECT_EQ(nullptr, module->getFunction("imp_dispatch.copy"));
  EXPECT_FALSE(has_alloc("cyc_root"));
  EXPECT_FALSE(has_alloc("cyc_mid1"));
  EXPECT_FALSE(has_alloc("cyc_mid2"));

  EXPECT_TRUE(has_call("vt_version_caller", "imp_calls_vt"));
  EXPECT_EQ(nullptr, module->getFunction("imp_calls_vt.copy"));
  EXPECT_TRUE(has_alloc("vt_version_caller"));

  EXPECT_TRUE(has_call("non_na_import_caller", "imp_calls_non_na"));
  EXPECT_EQ(nullptr, module->getFunction("imp_calls_non_na.copy"));
  EXPECT_EQ(nullptr, module->getFunction("imp_non_na.copy"));
  EXPECT_TRUE(has_alloc("non_na_import_caller"));

  EXPECT_TRUE(has_call("cap_store_caller", "imp_cap_store"));
  EXPECT_EQ(nullptr, module->getFunction("imp_cap_store.copy"));
  EXPECT_EQ(nullptr, module->getFunction("imp_cap_store.copy.specialized.1"));
  EXPECT_TRUE(has_alloc("cap_store_caller"));

  EXPECT_TRUE(has_call("cap_ret_caller", "imp_cap_ret"));
  EXPECT_EQ(nullptr, module->getFunction("imp_cap_ret.copy"));
  EXPECT_TRUE(has_alloc("cap_ret_caller"));

  EXPECT_TRUE(has_call("cap_native_caller", "imp_cap_native"));
  EXPECT_EQ(nullptr, module->getFunction("imp_cap_native.copy"));
  EXPECT_TRUE(has_alloc("cap_native_caller"));

  EXPECT_TRUE(has_call("cap_ind_caller", "imp_cap_ind"));
  EXPECT_EQ(nullptr, module->getFunction("imp_cap_ind.copy"));
  EXPECT_TRUE(has_alloc("cap_ind_caller"));

  // Non-inspectable imported targets are neither inspected nor redirected.
  EXPECT_TRUE(has_call("ffi_caller", "imp_ffi"));
  EXPECT_EQ(nullptr, module->getFunction("imp_ffi.copy"));
  EXPECT_TRUE(has_alloc("ffi_caller"));

  EXPECT_TRUE(has_call("noipa_exp_caller", "imp_noipa_exp"));
  EXPECT_EQ(nullptr, module->getFunction("imp_noipa_exp.copy"));
  EXPECT_TRUE(has_alloc("noipa_exp_caller"));

  EXPECT_TRUE(has_call("noipa_clean_caller", "imp_noipa_clean"));
  EXPECT_EQ(nullptr, module->getFunction("imp_noipa_clean.copy"));
  EXPECT_TRUE(has_alloc("noipa_clean_caller"));

  EXPECT_TRUE(has_call("nogen_caller", "imp_nogen"));
  EXPECT_EQ(nullptr, module->getFunction("imp_nogen.copy"));
  EXPECT_TRUE(has_alloc("nogen_caller"));

  EXPECT_TRUE(has_call("weak_caller", "imp_weak"));
  EXPECT_EQ(nullptr, module->getFunction("imp_weak.copy"));
  EXPECT_TRUE(has_alloc("weak_caller"));

  // Unchecked callers, unredirected copies, and needs_ffi callers keep
  // local_held behind NoIPA; the checked caller's call is redirected to the
  // fallback copy and its allocation is promoted.
  EXPECT_TRUE(has_call("unchecked_held_caller", "local_held"));
  EXPECT_TRUE(has_alloc("unchecked_held_caller"));
  EXPECT_TRUE(has_call("held_via_exposed_caller", "imp_calls_held"));
  EXPECT_EQ(nullptr, module->getFunction("imp_calls_held.copy"));
  EXPECT_TRUE(has_alloc("held_via_exposed_caller"));
  EXPECT_TRUE(has_call("ffi_held_caller", "local_held"));
  EXPECT_TRUE(has_alloc("ffi_held_caller"));
  EXPECT_TRUE(
    has_call("checked_held_caller", "local_held.noalloc_checked_copy"));
  EXPECT_FALSE(has_alloc("checked_held_caller"));

  // Part 2: Module where no calls are redirected (only imported
  // \noalloc\ copies with recorded calls), including a "pony.newcall" call to
  // an available_externally imported function that must not be inlined.
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "@llvm.compiler.used = appending global [2 x ptr] ["
      "ptr @imp_only_exp.copy, ptr @imp_newcall.copy], "
      "section \"llvm.metadata\"\n"
    "declare i64 @imp_only_exp(ptr, ptr) #1\n"
    "define internal i64 @imp_only_exp.copy(ptr %p, ptr %fn) #2 "
      "!pony.noalloc.checked_copy !0 {\n"
    "  %v = load i64, ptr %p\n"
    "  %r = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  %s = add i64 %v, %r\n"
    "  ret i64 %s\n"
    "}\n"
    "define i64 @only_exp_caller(ptr %ctx, ptr %fn) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 31, ptr %p\n"
    "  %r = call i64 @imp_only_exp(ptr %p, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @only_exp_mid(ptr %p, ptr %fn) #3 {\n"
    "  %r = call i64 @imp_only_exp(ptr %p, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @only_exp_wrap_caller(ptr %ctx, ptr %fn) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 33, ptr %p\n"
    "  %r = call i64 @only_exp_mid(ptr %p, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    "define available_externally i64 @imp_newcall(ptr %p, ptr %fn) #1 {\n"
    "  %v = load i64, ptr %p\n"
    "  %r = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  %s = add i64 %v, %r\n"
    "  ret i64 %s\n"
    "}\n"
    "define internal i64 @imp_newcall.copy(ptr %p, ptr %fn) #2 "
      "!pony.noalloc.checked_copy !1 {\n"
    "  %v = load i64, ptr %p\n"
    "  %r = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  %s = add i64 %v, %r\n"
    "  ret i64 %s\n"
    "}\n"
    "define i64 @only_newcall_caller(ptr %ctx, ptr %fn) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 37, ptr %p\n"
    "  %r = call i64 @imp_newcall(ptr %p, ptr %fn) \"pony.newcall\"\n"
    "  ret i64 %r\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { noinline \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #2 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #3 = { noinline \"pony.generated\" }\n"
    "!0 = !{ptr @imp_only_exp}\n"
    "!1 = !{ptr @imp_newcall}\n");
  run<pony::ResolveCheckedCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(has_call("only_exp_caller", "imp_only_exp"));
  EXPECT_EQ(nullptr, module->getFunction("imp_only_exp.copy"));
  EXPECT_FALSE(has_alloc("only_exp_caller"));
  EXPECT_TRUE(has_call("only_exp_mid", "imp_only_exp"));
  EXPECT_FALSE(has_alloc("only_exp_wrap_caller"));
  EXPECT_TRUE(has_call("only_newcall_caller", "imp_newcall"));
  EXPECT_EQ(nullptr, module->getFunction("imp_newcall.copy"));
  EXPECT_FALSE(has_alloc("only_newcall_caller"));

  // Part 3: Unredirected callers and unredirected copies stay isolated from
  // in-place redirection mutations on clean imported \noalloc\ copies and
  // shared local helpers, including mutually recursive clean copies; also
  // covers non-promotable cyclic SCC termination.
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "@sink = global ptr null\n"
    "@llvm.compiler.used = appending global [13 x ptr] ["
      "ptr @local_held.noalloc_unchecked, ptr @local_vt.noalloc_version, "
      "ptr @imp_clean_held.copy, ptr @imp_exp_to_clean_held.copy, "
      "ptr @imp_clean_vt.copy, ptr @imp_exp_helper.copy, "
      "ptr @imp_mrec_a.copy, ptr @imp_mrec_b.copy, "
      "ptr @imp_cap_dispatch.copy, ptr @imp_clean_via_helper.copy, "
      "ptr @imp_self_swap.copy, ptr @imp_clean_fwd.copy, "
      "ptr @vt_tbl], section \"llvm.metadata\"\n"
    "@vt_tbl = constant [1 x ptr] [ptr @local_vt]\n"
    "define i64 @local_held(ptr %p) #5 {\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    "define internal i64 @local_held.noalloc_unchecked(ptr %p) #3 "
      "!pony.noalloc.unchecked !0 {\n"
    "  store ptr %p, ptr @sink\n"
    "  ret i64 0\n"
    "}\n"
    "define i64 @local_vt(ptr %p) #4 {\n"
    "  store ptr %p, ptr @sink\n"
    "  ret i64 1\n"
    "}\n"
    "define internal i64 @local_vt.noalloc_version(ptr %p) #3 "
      "!pony.noalloc.version !1 {\n"
    "  %v = load i64, ptr %p\n"
    "  ret i64 %v\n"
    "}\n"
    // Clean copy calling local_held, shared by checked and unredirected calls.
    "declare i64 @imp_clean_held(ptr) #1\n"
    "define internal i64 @imp_clean_held.copy(ptr %p) #2 "
      "!pony.noalloc.checked_copy !2 {\n"
    "  %v = call i64 @local_held(ptr %p)\n"
    "  ret i64 %v\n"
    "}\n"
    "declare i64 @imp_exp_to_clean_held(ptr, ptr) #1\n"
    "define internal i64 @imp_exp_to_clean_held.copy(ptr %p, ptr %fn) #2 "
      "!pony.noalloc.checked_copy !3 {\n"
    "  %a = call i64 @imp_clean_held(ptr %p)\n"
    "  %b = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  %s = add i64 %a, %b\n"
    "  ret i64 %s\n"
    "}\n"
    "define i64 @chk_clean_held_caller(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 1, ptr %p\n"
    "  %r = call i64 @imp_clean_held(ptr %p)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @unchk_clean_held_caller(ptr %ctx) #3 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 2, ptr %p\n"
    "  %r = call i64 @imp_clean_held(ptr %p)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @exp_clean_held_caller(ptr %ctx, ptr %fn) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 3, ptr %p\n"
    "  %r = call i64 @imp_exp_to_clean_held(ptr %p, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    // Clean copy calling local_vt, shared by checked and unchecked callers.
    "declare i64 @imp_clean_vt(ptr) #1\n"
    "define internal i64 @imp_clean_vt.copy(ptr %p) #2 "
      "!pony.noalloc.checked_copy !4 {\n"
    "  %v = call i64 @local_vt(ptr %p)\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @chk_clean_vt_caller(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 4, ptr %p\n"
    "  %r = call i64 @imp_clean_vt(ptr %p)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @unchk_clean_vt_caller(ptr %ctx) #3 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 5, ptr %p\n"
    "  %r = call i64 @imp_clean_vt(ptr %p)\n"
    "  ret i64 %r\n"
    "}\n"
    // Local helper shared between an allocating checked caller and an
    // unredirected recorded-call copy.
    "define internal i64 @shared_held_helper(ptr %p) #3 {\n"
    "  %v = call i64 @local_held(ptr %p)\n"
    "  ret i64 %v\n"
    "}\n"
    "declare i64 @imp_exp_helper(ptr, ptr) #1\n"
    "define internal i64 @imp_exp_helper.copy(ptr %p, ptr %fn) #2 "
      "!pony.noalloc.checked_copy !5 {\n"
    "  %a = call i64 @shared_held_helper(ptr %p)\n"
    "  %b = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  %s = add i64 %a, %b\n"
    "  ret i64 %s\n"
    "}\n"
    "define i64 @chk_shared_helper_caller(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 6, ptr %p\n"
    "  %r = call i64 @shared_held_helper(ptr %p)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @exp_shared_helper_caller(ptr %ctx, ptr %fn) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 7, ptr %p\n"
    "  %r = call i64 @imp_exp_helper(ptr %p, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    // Mutually recursive clean copies calling local_held, shared by checked
    // and unchecked callers.
    "declare i64 @imp_mrec_a(ptr, i64) #1\n"
    "declare i64 @imp_mrec_b(ptr, i64) #1\n"
    "define internal i64 @imp_mrec_a.copy(ptr %p, i64 %n) #2 "
      "!pony.noalloc.checked_copy !6 {\n"
    "  %c = icmp eq i64 %n, 0\n"
    "  br i1 %c, label %done, label %step\n"
    "step:\n"
    "  %m = sub i64 %n, 1\n"
    "  %r = call i64 @imp_mrec_b(ptr %p, i64 %m)\n"
    "  ret i64 %r\n"
    "done:\n"
    "  ret i64 0\n"
    "}\n"
    "define internal i64 @imp_mrec_b.copy(ptr %p, i64 %n) #2 "
      "!pony.noalloc.checked_copy !7 {\n"
    "  %v = call i64 @local_held(ptr %p)\n"
    "  %c = icmp eq i64 %n, 0\n"
    "  br i1 %c, label %done, label %step\n"
    "step:\n"
    "  %m = sub i64 %n, 1\n"
    "  %r = call i64 @imp_mrec_a(ptr %p, i64 %m)\n"
    "  %s = add i64 %v, %r\n"
    "  ret i64 %s\n"
    "done:\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @chk_mrec_caller(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 8, ptr %p\n"
    "  %r = call i64 @imp_mrec_a(ptr %p, i64 2)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @unchk_mrec_caller(ptr %ctx) #3 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 9, ptr %p\n"
    "  %r = call i64 @imp_mrec_a(ptr %p, i64 2)\n"
    "  ret i64 %r\n"
    "}\n"
    // Non-promotable mutual cycle through a recorded-call copy.
    "declare i64 @imp_cap_dispatch(i64, ptr, ptr, ptr) #1\n"
    "define i64 @cyc_cap1(ptr %ctx, ptr %p, ptr %fn) #0 {\n"
    "  %b1 = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  %r = call i64 @imp_cap_dispatch(i64 1, ptr %ctx, ptr %b1, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @cyc_cap2(ptr %ctx, ptr %p, ptr %fn) #0 {\n"
    "  %b2 = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  %r = call i64 @imp_cap_dispatch(i64 2, ptr %ctx, ptr %b2, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    "define internal i64 @imp_cap_dispatch.copy(i64 %tag, ptr %ctx, ptr %p, "
      "ptr %fn) #2 !pony.noalloc.checked_copy !8 {\n"
    "  switch i64 %tag, label %leaf [i64 1, label %s2 i64 2, label %s1]\n"
    "s2:\n"
    "  %r2 = call i64 @cyc_cap2(ptr %ctx, ptr %p, ptr %fn)\n"
    "  ret i64 %r2\n"
    "s1:\n"
    "  %r1 = call i64 @cyc_cap1(ptr %ctx, ptr %p, ptr %fn)\n"
    "  ret i64 %r1\n"
    "leaf:\n"
    "  store ptr %p, ptr @sink\n"
    "  %r = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  ret i64 %r\n"
    "}\n"
    // Clean copy reaching local_vt only through an intermediate local helper.
    "define internal i64 @clean_vt_helper(ptr %p) #3 {\n"
    "  %v = call i64 @local_vt(ptr %p)\n"
    "  ret i64 %v\n"
    "}\n"
    "declare i64 @imp_clean_via_helper(ptr) #1\n"
    "define internal i64 @imp_clean_via_helper.copy(ptr %p) #2 "
      "!pony.noalloc.checked_copy !9 {\n"
    "  %v = call i64 @clean_vt_helper(ptr %p)\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @chk_via_helper_caller(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 10, ptr %p\n"
    "  %r = call i64 @imp_clean_via_helper(ptr %p)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @unchk_via_helper_caller(ptr %ctx) #3 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 11, ptr %p\n"
    "  %r = call i64 @imp_clean_via_helper(ptr %p)\n"
    "  ret i64 %r\n"
    "}\n"
    // Self-recursive clean copy swapping args before calling local_vt.
    "declare i64 @imp_self_swap(ptr, ptr, i64) #1\n"
    "define internal i64 @imp_self_swap.copy(ptr %a, ptr %b, i64 %n) #2 "
      "!pony.noalloc.checked_copy !10 {\n"
    "  %c = icmp eq i64 %n, 0\n"
    "  br i1 %c, label %base, label %rec\n"
    "rec:\n"
    "  %r = call i64 @imp_self_swap.copy(ptr %b, ptr %a, i64 0)\n"
    "  ret i64 %r\n"
    "base:\n"
    "  %v = call i64 @local_vt(ptr %b)\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @chk_self_swap_caller(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 12, ptr %p\n"
    "  %r = call i64 @imp_self_swap(ptr %p, ptr null, i64 1)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @unchk_self_swap_caller(ptr %ctx) #3 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 13, ptr %p\n"
    "  %r = call i64 @imp_self_swap(ptr %p, ptr null, i64 1)\n"
    "  ret i64 %r\n"
    "}\n"
    // Clean copy whose only direct callers are an allocating checked root and
    // a non-allocating checked root called by an unchecked allocating caller.
    "declare i64 @imp_clean_fwd(ptr) #1\n"
    "define internal i64 @imp_clean_fwd.copy(ptr %p) #2 "
      "!pony.noalloc.checked_copy !11 {\n"
    "  %v = call i64 @local_vt(ptr %p)\n"
    "  ret i64 %v\n"
    "}\n"
    "define i64 @chk_clean_fwd_caller(ptr %ctx) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 14, ptr %p\n"
    "  %r = call i64 @imp_clean_fwd(ptr %p)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @nonalloc_checked_fwd(ptr %p) #0 {\n"
    "  %r = call i64 @imp_clean_fwd(ptr %p)\n"
    "  ret i64 %r\n"
    "}\n"
    "define i64 @unchk_via_fwd_caller(ptr %ctx) #3 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 15, ptr %p\n"
    "  %r = call i64 @nonalloc_checked_fwd(ptr %p)\n"
    "  ret i64 %r\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { noinline \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #2 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "attributes #3 = { \"pony.generated\" }\n"
    "attributes #4 = { noinline \"pony.virtual_target\"=\"vt\" "
      "\"pony.generated\" }\n"
    "attributes #5 = { noinline noduplicate noipa \"pony.held_checked\"=\"\" "
      "\"pony.virtual_target\"=\"held\" \"pony.generated\" }\n"
    "!0 = !{ptr @local_held}\n"
    "!1 = !{ptr @local_vt}\n"
    "!2 = !{ptr @imp_clean_held}\n"
    "!3 = !{ptr @imp_exp_to_clean_held}\n"
    "!4 = !{ptr @imp_clean_vt}\n"
    "!5 = !{ptr @imp_exp_helper}\n"
    "!6 = !{ptr @imp_mrec_a}\n"
    "!7 = !{ptr @imp_mrec_b}\n"
    "!8 = !{ptr @imp_cap_dispatch}\n"
    "!9 = !{ptr @imp_clean_via_helper}\n"
    "!10 = !{ptr @imp_self_swap}\n"
    "!11 = !{ptr @imp_clean_fwd}\n");
  run<pony::ResolveCheckedCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(has_call("chk_clean_held_caller", "imp_clean_held.copy"));
  EXPECT_FALSE(has_alloc("chk_clean_held_caller"));
  EXPECT_TRUE(has_call("unchk_clean_held_caller", "imp_clean_held"));
  EXPECT_TRUE(has_alloc("unchk_clean_held_caller"));
  EXPECT_TRUE(has_call("exp_clean_held_caller", "imp_exp_to_clean_held"));
  EXPECT_TRUE(has_alloc("exp_clean_held_caller"));
  EXPECT_EQ(nullptr,
    module->getFunction("imp_clean_held.copy.noalloc_inspect"));

  EXPECT_TRUE(has_call("chk_clean_vt_caller", "imp_clean_vt.copy"));
  EXPECT_FALSE(has_alloc("chk_clean_vt_caller"));
  EXPECT_TRUE(has_call("unchk_clean_vt_caller", "imp_clean_vt"));
  EXPECT_TRUE(has_alloc("unchk_clean_vt_caller"));
  EXPECT_EQ(nullptr, module->getFunction("imp_clean_vt.copy.noalloc_inspect"));

  EXPECT_TRUE(
    has_call("chk_shared_helper_caller", "shared_held_helper.noalloc_priv"));
  EXPECT_FALSE(has_alloc("chk_shared_helper_caller"));
  EXPECT_TRUE(has_call("exp_shared_helper_caller", "imp_exp_helper"));
  EXPECT_TRUE(has_alloc("exp_shared_helper_caller"));

  EXPECT_TRUE(has_call("chk_mrec_caller", "imp_mrec_a.copy"));
  EXPECT_FALSE(has_alloc("chk_mrec_caller"));
  EXPECT_TRUE(has_call("unchk_mrec_caller", "imp_mrec_a"));
  EXPECT_TRUE(has_alloc("unchk_mrec_caller"));
  EXPECT_EQ(nullptr, module->getFunction("imp_mrec_a.copy.noalloc_inspect"));
  EXPECT_EQ(nullptr, module->getFunction("imp_mrec_b.copy.noalloc_inspect"));

  EXPECT_TRUE(has_alloc("cyc_cap1"));
  EXPECT_TRUE(has_alloc("cyc_cap2"));

  EXPECT_TRUE(has_call("chk_via_helper_caller", "imp_clean_via_helper.copy"));
  EXPECT_FALSE(has_alloc("chk_via_helper_caller"));
  EXPECT_TRUE(has_call("unchk_via_helper_caller", "imp_clean_via_helper"));
  EXPECT_TRUE(has_alloc("unchk_via_helper_caller"));

  EXPECT_TRUE(has_call("chk_self_swap_caller", "imp_self_swap.copy"));
  EXPECT_FALSE(has_alloc("chk_self_swap_caller"));
  EXPECT_TRUE(has_call("unchk_self_swap_caller", "imp_self_swap"));
  EXPECT_TRUE(has_alloc("unchk_self_swap_caller"));

  EXPECT_TRUE(has_call("chk_clean_fwd_caller", "imp_clean_fwd.copy"));
  EXPECT_FALSE(has_alloc("chk_clean_fwd_caller"));
  EXPECT_TRUE(has_call("nonalloc_checked_fwd", "imp_clean_fwd"));
  EXPECT_TRUE(has_alloc("unchk_via_fwd_caller"));

  // Part 4: Fallback scan when llvm.compiler.used is absent.
  parse(
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "declare i64 @imp_nocu(ptr, ptr) #1\n"
    "define internal i64 @imp_nocu.copy(ptr %p, ptr %fn) #2 "
      "!pony.noalloc.checked_copy !0 {\n"
    "  %v = load i64, ptr %p\n"
    "  %r = call i64 %fn() \"pony.recorded_call\"=\"m\"\n"
    "  %s = add i64 %v, %r\n"
    "  ret i64 %s\n"
    "}\n"
    "define i64 @nocu_caller(ptr %ctx, ptr %fn) #0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  store i64 41, ptr %p\n"
    "  %r = call i64 @imp_nocu(ptr %p, ptr %fn)\n"
    "  ret i64 %r\n"
    "}\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { noinline \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #2 = { noinline \"pony.checked_only\" \"pony.generated\" }\n"
    "!0 = !{ptr @imp_nocu}\n");
  run<pony::ResolveCheckedCalls>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(has_call("nocu_caller", "imp_nocu"));
  EXPECT_EQ(nullptr, module->getFunction("imp_nocu.copy"));
  EXPECT_FALSE(has_alloc("nocu_caller"));
}

TEST_F(NoAllocIRTest, NoAllocCheckUncheckedFixpointAndOptimizeGcCallsNoIPA)
{
  // Part 1: OptimizeGcCalls must skip NoIPA on ordinary, transitive callee, or
  // collecting copy, while still optimizing across clean available_externally
  // ThinLTO imports.
  parse(
    "@pairs = private constant [8 x ptr] "
      "[ptr @ord_noipa, ptr @col_ord_noipa, "
      " ptr @ord_calls_noipa, ptr @col_calls_noipa, "
      " ptr @ord_col_noipa, ptr @col_noipa, "
      " ptr @ord_calls_avail, ptr @col_calls_avail], !pony.gc.pairs !0\n"
    "@llvm.compiler.used = appending global [1 x ptr] [ptr @pairs], "
      "section \"llvm.metadata\"\n"
    "declare ptr @ponyint_gc_poll(ptr, ptr, ptr)\n"
    "define void @ord_noipa(ptr %x) #0 { ret void }\n"
    "define void @col_ord_noipa(ptr %x, ptr %frame) #1 { ret void }\n"
    "define void @callee_noipa() #0 { ret void }\n"
    "define void @ord_calls_noipa(ptr %x) #1 {\n"
    "  call void @callee_noipa()\n"
    "  ret void\n"
    "}\n"
    "define void @col_calls_noipa(ptr %x, ptr %frame) #1 {\n"
    "  %p = call ptr @ponyint_gc_poll(ptr %x, ptr %frame, ptr null)\n"
    "  ret void\n"
    "}\n"
    "define void @ord_col_noipa(ptr %x) #1 { ret void }\n"
    "define void @col_noipa(ptr %x, ptr %frame) #0 { ret void }\n"
    "define available_externally void @avail_clean() #1 { ret void }\n"
    "define void @ord_calls_avail(ptr %x) #1 {\n"
    "  call void @avail_clean()\n"
    "  ret void\n"
    "}\n"
    "define void @col_calls_avail(ptr %x, ptr %frame) #1 {\n"
    "  %p = call ptr @ponyint_gc_poll(ptr %x, ptr %frame, ptr null)\n"
    "  ret void\n"
    "}\n"
    "define void @caller(ptr %x, ptr %frame) #1 {\n"
    "  call void @col_ord_noipa(ptr %x, ptr %frame)\n"
    "  call void @col_calls_noipa(ptr %x, ptr %frame)\n"
    "  call void @col_noipa(ptr %x, ptr %frame)\n"
    "  call void @col_calls_avail(ptr %x, ptr %frame)\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { noipa \"pony.held_noipa\"=\"\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "!0 = !{}\n");
  run<pony::OptimizeGcCalls>(pony::OptimizeGcCalls(true));
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  auto caller_calls = [&](const char* callee)
  {
    for(auto& inst : llvm::instructions(*module->getFunction("caller")))
      if(auto* cb = llvm::dyn_cast<llvm::CallBase>(&inst))
        if(auto* c = cb->getCalledFunction())
          if(c->getName() == callee)
            return true;
    return false;
  };
  EXPECT_TRUE(caller_calls("col_ord_noipa"));
  EXPECT_TRUE(caller_calls("col_calls_noipa"));
  EXPECT_TRUE(caller_calls("col_noipa"));
  EXPECT_TRUE(caller_calls("ord_calls_avail"));

  // Part 2: Monotonic 2-iteration fixpoint settlement of local held targets
  // before .noalloc_version settlement, all keep/revert clauses, symbol
  // attribute preservation on revert, and ignoring specialized clones.
  parse(
    "$c_t1 = comdat any\n"
    "declare ptr @pony_alloc_small(ptr, i32)\n"
    "@vtable = constant [10 x ptr] "
      "[ptr @t_keep, ptr @t_keep_noipa, ptr @t_keep_rec, "
      " ptr @t1, ptr @t_iter1, ptr @t_iter2, ptr @t_ver_dep, "
      " ptr @t_both_clean, ptr @t_rec_only, ptr @t_ver]\n"
    "@llvm.compiler.used = appending global [10 x ptr] "
      "[ptr @u_keep, ptr @u_keep_noipa, ptr @u_keep_rec, "
      " ptr @u1, ptr @u_iter1, ptr @u_iter2, ptr @v_dep, "
      " ptr @u_both_clean, ptr @u_rec_only, ptr @v_fail], "
      "section \"llvm.metadata\"\n"
    "define void @t_keep(ptr %ctx) #0 { ret void }\n"
    "define internal void @u_keep(ptr %ctx) #3 !pony.noalloc.unchecked !0 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define internal void @u_keep.specialized.1(ptr %ctx) #3 "
      "!pony.noalloc.unchecked !0 {\n"
    "  ret void\n"
    "}\n"
    "define void @t_keep_noipa(ptr %ctx) #4 { ret void }\n"
    "define internal void @u_keep_noipa(ptr %ctx) #3 "
      "!pony.noalloc.unchecked !1 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define void @t_keep_rec(ptr %fn, ptr %ctx) #6 { ret void }\n"
    "define internal void @u_keep_rec(ptr %fn, ptr %ctx) #3 "
      "!pony.noalloc.unchecked !5 {\n"
    "  call void %fn() \"pony.recorded_call\"=\"n\"\n"
    "  ret void\n"
    "}\n"
    "define dso_local hidden void @t1(ptr %fn, ptr %ctx) unnamed_addr "
      "#1 comdat($c_t1) {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define internal void @u1(ptr %fn, ptr %ctx) #3 "
      "!pony.noalloc.unchecked !2 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  call void %fn() \"pony.recorded_call\"=\"n\"\n"
    "  ret void\n"
    "}\n"
    "define void @t_iter1(ptr %ctx) #8 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define internal void @u_iter1(ptr %ctx) #3 !pony.noalloc.unchecked !9 {\n"
    "  ret void\n"
    "}\n"
    "define void @t_iter2(ptr %ctx) #2 { ret void }\n"
    "define internal void @u_iter2(ptr %ctx) #3 !pony.noalloc.unchecked !3 {\n"
    "  call void @t_iter1(ptr %ctx)\n"
    "  ret void\n"
    "}\n"
    "define void @t_ver_dep(ptr %ctx) #5 {\n"
    "  call void @t_iter1(ptr %ctx)\n"
    "  ret void\n"
    "}\n"
    "define internal void @v_dep(ptr %ctx) #3 !pony.noalloc.version !4 {\n"
    "  ret void\n"
    "}\n"
    "define void @t_both_clean(ptr %ctx) #9 { ret void }\n"
    "define internal void @u_both_clean(ptr %ctx) #3 "
      "!pony.noalloc.unchecked !10 {\n"
    "  call void @clean_marker()\n"
    "  ret void\n"
    "}\n"
    "define void @clean_marker() #3 { ret void }\n"
    "define void @t_rec_only(ptr %fn, ptr %ctx) #10 {\n"
    "  call void %fn() \"pony.recorded_call\"=\"n\"\n"
    "  ret void\n"
    "}\n"
    "define internal void @u_rec_only(ptr %fn, ptr %ctx) #3 "
      "!pony.noalloc.unchecked !11 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define void @t_ver(ptr %fn, ptr %ctx) #11 {\n"
    "  %p = call ptr @pony_alloc_small(ptr %ctx, i32 0)\n"
    "  ret void\n"
    "}\n"
    "define internal void @v_fail(ptr %fn, ptr %ctx) #3 "
      "!pony.noalloc.version !12 {\n"
    "  call void @t1(ptr %fn, ptr %ctx) \"pony.recorded_call\"=\"m\"\n"
    "  ret void\n"
    "}\n"
    "define void @direct_user(ptr %fn, ptr %ctx) #3 {\n"
    "  call void @t1(ptr %fn, ptr %ctx)\n"
    "  ret void\n"
    "}\n"
    "define void @check_keep(ptr %fn, ptr %ctx) #7 {\n"
    "  call void @t_keep(ptr %ctx) \"pony.recorded_call\"=\"k\"\n"
    "  call void @t_keep_rec(ptr %fn, ptr %ctx) \"pony.recorded_call\"=\"k\"\n"
    "  ret void\n"
    "}\n"
    "attributes #0 = { noipa \"pony.held_noipa\"=\"\" "
      "\"pony.virtual_target\"=\"t_keep\" \"pony.generated\" }\n"
    "attributes #1 = { noipa \"pony.held_noipa\"=\"\" "
      "\"pony.virtual_target\"=\"t1\" \"pony.generated\" }\n"
    "attributes #2 = { noipa \"pony.held_noipa\"=\"\" "
      "\"pony.virtual_target\"=\"t_iter2\" \"pony.generated\" }\n"
    "attributes #3 = { \"pony.generated\" }\n"
    "attributes #4 = { noipa \"pony.held_noipa\"=\"noipa\" "
      "\"pony.virtual_target\"=\"t_keep_noipa\" \"pony.generated\" }\n"
    "attributes #5 = { noinline \"pony.virtual_target\"=\"t_ver_dep\" "
      "\"pony.generated\" }\n"
    "attributes #6 = { noipa \"pony.held_noipa\"=\"\" "
      "\"pony.virtual_target\"=\"t_keep_rec\" \"pony.generated\" }\n"
    "attributes #7 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #8 = { noipa \"pony.held_noipa\"=\"\" "
      "\"pony.virtual_target\"=\"t_iter1\" \"pony.generated\" }\n"
    "attributes #9 = { noipa \"pony.held_noipa\"=\"\" "
      "\"pony.virtual_target\"=\"t_both_clean\" \"pony.generated\" }\n"
    "attributes #10 = { noipa \"pony.held_noipa\"=\"\" "
      "\"pony.virtual_target\"=\"t_rec_only\" \"pony.generated\" }\n"
    "attributes #11 = { noinline \"pony.virtual_target\"=\"t_ver\" "
      "\"pony.generated\" }\n"
    "!pony.call.targets = !{!6, !7, !8}\n"
    "!0 = !{ptr @t_keep}\n"
    "!1 = !{ptr @t_keep_noipa}\n"
    "!2 = !{ptr @t1}\n"
    "!3 = !{ptr @t_iter2}\n"
    "!4 = !{ptr @t_ver_dep}\n"
    "!5 = !{ptr @t_keep_rec}\n"
    "!6 = !{!\"k\", !\"t_keep\", !\"TKeep\", !\"t_keep_rec\", !\"TKeepRec\"}\n"
    "!7 = !{!\"m\", !\"t1\", !\"T1\"}\n"
    "!8 = !{!\"n\", !\"t_ver\", !\"TVer\"}\n"
    "!9 = !{ptr @t_iter1}\n"
    "!10 = !{ptr @t_both_clean}\n"
    "!11 = !{ptr @t_rec_only}\n"
    "!12 = !{ptr @t_ver}\n");
  run<pony::NoAllocCheck>();
  EXPECT_FALSE(llvm::verifyModule(*module, &llvm::errs()));
  EXPECT_TRUE(errors.empty());
  EXPECT_TRUE(pony::noalloc_errors().empty());

  auto calls_in = [&](const char* caller, const char* callee)
  {
    llvm::Function* fn = module->getFunction(caller);
    EXPECT_NE(nullptr, fn) << caller;
    if(fn == nullptr)
      return false;
    for(auto& inst : llvm::instructions(*fn))
      if(auto* cb = llvm::dyn_cast<llvm::CallBase>(&inst))
        if(auto* c = cb->getCalledFunction())
          if(c->getName() == callee)
            return true;
    return false;
  };

  auto has_alloc = [&](const char* name)
  {
    llvm::Function* fn = module->getFunction(name);
    EXPECT_NE(nullptr, fn) << name;
    if(fn == nullptr)
      return false;
    for(auto& inst : llvm::instructions(*fn))
      if(pony::RemoveNativeStoreChecksOfNewObjects::is_heap_allocation(&inst))
        return true;
    return false;
  };

  auto* t_keep = module->getFunction("t_keep");
  ASSERT_NE(nullptr, t_keep);
  EXPECT_TRUE(t_keep->hasExternalLinkage());
  EXPECT_TRUE(t_keep->hasFnAttribute(PONY_ATTR_VIRTUAL_TARGET));
  EXPECT_FALSE(t_keep->hasFnAttribute(llvm::Attribute::NoIPA));
  EXPECT_FALSE(t_keep->hasFnAttribute(PONY_ATTR_HELD_NOIPA));
  EXPECT_EQ(nullptr, module->getFunction("u_keep"));
  EXPECT_EQ(nullptr, module->getFunction("u_keep.specialized.1"));

  auto* t_keep_noipa = module->getFunction("t_keep_noipa");
  ASSERT_NE(nullptr, t_keep_noipa);
  EXPECT_TRUE(t_keep_noipa->hasFnAttribute(llvm::Attribute::NoIPA));
  EXPECT_FALSE(t_keep_noipa->hasFnAttribute(PONY_ATTR_HELD_NOIPA));

  auto* t_keep_rec = module->getFunction("t_keep_rec");
  ASSERT_NE(nullptr, t_keep_rec);
  EXPECT_FALSE(t_keep_rec->hasFnAttribute(PONY_ATTR_HELD_NOIPA));
  EXPECT_EQ(nullptr, module->getFunction("u_keep_rec"));

  auto* t1 = module->getFunction("t1");
  ASSERT_NE(nullptr, t1);
  EXPECT_TRUE(t1->hasExternalLinkage());
  EXPECT_TRUE(t1->hasHiddenVisibility());
  EXPECT_TRUE(t1->isDSOLocal());
  EXPECT_TRUE(t1->hasGlobalUnnamedAddr());
  ASSERT_NE(nullptr, t1->getComdat());
  EXPECT_EQ("c_t1", t1->getComdat()->getName());
  EXPECT_TRUE(t1->hasFnAttribute(PONY_ATTR_VIRTUAL_TARGET));
  EXPECT_EQ(t1,
    module->getNamedGlobal("vtable")->getInitializer()->getOperand(3));
  EXPECT_EQ(nullptr, module->getFunction("t1.checked"));
  EXPECT_EQ(nullptr, module->getFunction("u1"));
  bool t1_has_recorded = false;
  for(auto& inst : llvm::instructions(*t1))
    if(auto* cb = llvm::dyn_cast<llvm::CallBase>(&inst))
      if(cb->hasFnAttr(PONY_ATTR_RECORDED_CALL))
        t1_has_recorded = true;
  EXPECT_TRUE(t1_has_recorded);
  EXPECT_TRUE(calls_in("direct_user", "t1"));

  // Iteration 1 reverted @t_iter1 to clean @u_iter1; iteration 2 then saw
  // @u_iter2 was clean and reverted @t_iter2 (now calling @t_iter1); Phase 2
  // then saw @t_ver_dep was clean and discarded @v_dep.
  EXPECT_FALSE(has_alloc("t_iter1"));
  EXPECT_TRUE(calls_in("t_iter2", "t_iter1"));
  EXPECT_EQ(nullptr, module->getFunction("t_iter2.checked"));
  EXPECT_EQ(nullptr, module->getFunction("u_iter2"));
  EXPECT_EQ(nullptr, module->getFunction("t_ver_dep.direct"));
  EXPECT_EQ(nullptr, module->getFunction("v_dep"));

  // Clean-unchecked/clean-target and allocating-unchecked/recorded-call-target
  // both reverted onto their unchecked snapshots.
  EXPECT_TRUE(calls_in("t_both_clean", "clean_marker"));
  EXPECT_TRUE(has_alloc("t_rec_only"));

  EXPECT_EQ(nullptr, module->getFunction("v_fail"));
  EXPECT_TRUE(has_alloc("t_ver"));
}

TEST_F(NoAllocLTOTest, ThinLTOSplitSummaryForcesImportsAndVirtualEdges)
{
  const char* callees =
    "class CrossBox\n"
    "  var n: U64\n"
    "  new create(n': U64) => n = n'\n"
    "\n"
    "trait val CrossOp\n"
    "  fun run(n: U64): U64\n"
    "\n"
    "primitive CrossTarget1 is CrossOp\n"
    "  fun run(n: U64): U64 => CrossBox(n + 1).n\n"
    "primitive CrossTarget2 is CrossOp\n"
    "  fun run(n: U64): U64 => n + 2\n"
    "primitive CrossTarget3 is CrossOp\n"
    "  fun run(n: U64): U64 => n + 3\n"
    "primitive CrossTarget4 is CrossOp\n"
    "  fun run(n: U64): U64 => n + 4\n"
    "primitive CrossTarget5 is CrossOp\n"
    "  fun run(n: U64): U64 => n + 5\n"
    "\n"
    "primitive CrossWrapper\n"
    "  fun \\noalloc\\ run_op(op: CrossOp, n: U64): U64 => _run_op(op, n)\n"
    "  fun \\noinline\\ _run_op(op: CrossOp, n: U64): U64 => op.run(n)\n"
    "\n"
    "primitive CrossNoAlloc\n"
    "  fun \\noalloc\\ apply(n: U64): U64 => n + 10\n"
    "\n"
    "primitive CrossNoInline\n"
    "  fun \\noalloc, noinline\\ apply(n: U64): U64 => _inner(n)\n"
    "  fun \\noinline\\ _inner(n: U64): U64 => n + 20\n"
    "  fun \\noalloc, noinline\\ @scalar_bare(n: U64): U64 => n + 30\n"
    "\n"
    "trait val CrossNoAllocTrait\n"
    "  fun \\noalloc\\ get(n: U64): U64\n"
    "\n"
    "primitive CrossNoAllocImpl1 is CrossNoAllocTrait\n"
    "  fun \\noalloc\\ get(n: U64): U64 => n + 101\n"
    "primitive CrossNoAllocImpl2 is CrossNoAllocTrait\n"
    "  fun \\noalloc\\ get(n: U64): U64 => n + 102\n"
    "primitive CrossNoAllocImpl3 is CrossNoAllocTrait\n"
    "  fun \\noalloc\\ get(n: U64): U64 => n + 103\n"
    "primitive CrossNoAllocMergedBefore\n"
    "  fun \\noalloc, noinline\\ peer(n: U64): U64 =>\n"
    "    if (n and 1) == 0 then\n"
    "      (n * 3) + 105\n"
    "    else\n"
    "      (n * 5) xor 17\n"
    "    end\n"
    "\n"
    "primitive CrossNoAllocImpl4 is CrossNoAllocTrait\n"
    "  fun \\noalloc\\ get(n: U64): U64 => n + 104\n"
    "primitive CrossNoAllocImpl5 is CrossNoAllocTrait\n"
    "  fun \\noalloc, noinline\\ get(n: U64): U64 =>\n"
    "    if (n and 1) == 0 then\n"
    "      (n * 3) + 105\n"
    "    else\n"
    "      (n * 5) xor 17\n"
    "    end\n"
    "\n"
    "primitive CrossNoAllocMergedAfter\n"
    "  fun \\noalloc, noinline\\ peer(n: U64): U64 =>\n"
    "    if (n and 1) == 0 then\n"
    "      (n * 3) + 105\n"
    "    else\n"
    "      (n * 5) xor 17\n"
    "    end\n"
    "\n"
    "trait val CrossMixedTrait\n"
    "  fun mix(n: U64): U64\n"
    "\n"
    "primitive CrossMixedNoAlloc is CrossMixedTrait\n"
    "  fun \\noalloc\\ mix(n: U64): U64 => n + 201\n"
    "primitive CrossMixedPlain1 is CrossMixedTrait\n"
    "  fun mix(n: U64): U64 => CrossBox(n + 202).n\n"
    "primitive CrossMixedPlain2 is CrossMixedTrait\n"
    "  fun mix(n: U64): U64 => n + 203\n"
    "primitive CrossMixedPlain3 is CrossMixedTrait\n"
    "  fun mix(n: U64): U64 => n + 204\n"
    "primitive CrossMixedPlain4 is CrossMixedTrait\n"
    "  fun mix(n: U64): U64 => n + 205\n"
    "\n"
    "trait val CrossScalarBareTrait\n"
    "  fun \\noalloc\\ @get(n: U64): U64\n"
    "\n"
    "primitive CrossScalarBare1 is CrossScalarBareTrait\n"
    "  fun \\noalloc, noinline\\ @get(n: U64): U64 => n + 301\n"
    "primitive CrossScalarBare2 is CrossScalarBareTrait\n"
    "  fun \\noalloc, noinline\\ @get(n: U64): U64 => n + 302\n"
    "primitive CrossScalarBare3 is CrossScalarBareTrait\n"
    "  fun \\noalloc, noinline\\ @get(n: U64): U64 => n + 303\n"
    "primitive CrossScalarBare4 is CrossScalarBareTrait\n"
    "  fun \\noalloc, noinline\\ @get(n: U64): U64 => n + 304\n"
    "primitive CrossScalarBare5 is CrossScalarBareTrait\n"
    "  fun \\noalloc, noinline\\ @get(n: U64): U64 => n + 305\n"
    "\n"
    "interface NeedsFFIIface\n"
    "  fun ref m(): U64\n"
    "\n"
    "class NeedsFFIOk\n"
    "  new create() => None\n"
    "  fun ref m(): U64 => 2\n"
    "\n"
    "primitive NeedsFFIPrim\n"
    "  fun ref m(): U64 => 1\n";

  const char* src =
    "use \"callees\"\n"
    "\n"
    "primitive Caller\n"
    "  fun \\noalloc\\ run_all(op: CrossOp, nt: CrossNoAllocTrait,\n"
    "    mt: CrossMixedTrait, st: CrossScalarBareTrait, n: U64): U64\n"
    "  =>\n"
    "    _run(op, n) + CrossWrapper.run_op(op, n) + CrossNoAlloc(n) +\n"
    "      CrossNoInline(n) + CrossNoInline.scalar_bare(n) +\n"
    "      _run_noalloc_trait(nt, n) + _run_mixed(mt, n) +\n"
    "      _run_scalar_bare(st, n)\n"
    "\n"
    "  fun \\noinline\\ _run(op: CrossOp, n: U64): U64 =>\n"
    "    let a = op.run(n) + CrossTarget1.run(n)\n"
    "    op.run(a)\n"
    "\n"
    "  fun \\noinline\\ _run_noalloc_trait(\n"
    "    nt: CrossNoAllocTrait, n: U64): U64\n"
    "  =>\n"
    "    nt.get(n)\n"
    "\n"
    "  fun \\noinline\\ _run_mixed(mt: CrossMixedTrait, n: U64): U64 =>\n"
    "    mt.mix(n)\n"
    "\n"
    "  fun \\noinline\\ _run_scalar_bare(\n"
    "    st: CrossScalarBareTrait, n: U64): U64\n"
    "  =>\n"
    "    st.get(n)\n"
    "\n"
    "  fun \\noalloc\\ reach_ffi(x: NeedsFFIIface ref): U64 =>\n"
    "    _reach_ffi(x)\n"
    "\n"
    "  fun _reach_ffi(x: NeedsFFIIface ref): U64 =>\n"
    "    match x\n"
    "    | let p: NeedsFFIPrim ref => p.m()\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let ops: Array[CrossOp] = [\n"
    "      CrossTarget1; CrossTarget2; CrossTarget3\n"
    "      CrossTarget4; CrossTarget5\n"
    "    ]\n"
    "    let nts: Array[CrossNoAllocTrait] = [\n"
    "      CrossNoAllocImpl1; CrossNoAllocImpl2; CrossNoAllocImpl3\n"
    "      CrossNoAllocImpl4; CrossNoAllocImpl5\n"
    "    ]\n"
    "    let mts: Array[CrossMixedTrait] = [\n"
    "      CrossMixedNoAlloc; CrossMixedPlain1; CrossMixedPlain2\n"
    "      CrossMixedPlain3; CrossMixedPlain4\n"
    "    ]\n"
    "    let sts: Array[CrossScalarBareTrait] = [\n"
    "      CrossScalarBare1; CrossScalarBare2; CrossScalarBare3\n"
    "      CrossScalarBare4; CrossScalarBare5\n"
    "    ]\n"
    "    for op in ops.values() do\n"
    "      for nt in nts.values() do\n"
    "        for mt in mts.values() do\n"
    "          for st in sts.values() do\n"
    "            Caller.run_all(op, nt, mt, st, 1)\n"
    "          end\n"
    "        end\n"
    "      end\n"
    "    end\n"
    "    CrossNoAllocMergedBefore.peer(1)\n"
    "    CrossNoAllocMergedAfter.peer(1)\n"
    "    Caller.reach_ffi(NeedsFFIOk)";

  add_module("callees", callees);

  struct CleanupGuard
  {
    std::string dir;
    const char** files = nullptr;
    size_t count = 0;

    ~CleanupGuard()
    {
      if(files != nullptr)
        cleanup_bc_files(files, count);
      if(!dir.empty())
      {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        EXPECT_FALSE(ec) << ec.message();
      }
    }
  } guard{make_test_dir(testing::TempDir() + "ponyc_noalloc_split")};

  opt.release = true;
  opt.fat_lto = false;
  opt.output = guard.dir.c_str();
  TEST_COMPILE(src);
  ASSERT_TRUE(pony_specific_opt(compile));
  ASSERT_GT(compile->per_module_count, 1u);

  ASSERT_TRUE(split_and_emit_bitcode(compile, &guard.files, &guard.count));
  ASSERT_EQ(compile->per_module_count, guard.count);

  bool checked_noalloc = false;
  bool checked_noinline = false;
  bool checked_scalar_bare = false;
  bool checked_scalar_bare_vt = false;
  bool checked_inner = false;
  bool checked_target = false;
  bool checked_noalloc_target = false;
  bool checked_noalloc_trait_edges = false;
  bool checked_mixed_edges = false;
  bool checked_scalar_bare_edges = false;
  bool checked_caller_edges = false;
  bool checked_same_mod_edges = false;
  bool checked_needs_ffi = false;
  llvm::GlobalValue::GUID target1_guid = 0;
  llvm::GlobalValue::GUID target2_guid = 0;
  llvm::GlobalValue::GUID noalloc_impl1_guid = 0;
  llvm::GlobalValue::GUID noalloc_merged_guid = 0;
  llvm::GlobalValue::GUID scalar_bare1_guid = 0;
  llvm::GlobalValue::GUID mixed_noalloc_guid = 0;
  llvm::GlobalValue::GUID mixed_plain1_guid = 0;
  bool checked_noalloc_merged = false;
  unsigned multi_block_merged_defs = 0;

  // Collect target GUIDs across all bitcode files first because module order
  // is arbitrary.
  for(size_t i = 0; i < guard.count; i++)
  {
    auto buf = llvm::MemoryBuffer::getFile(guard.files[i]);
    ASSERT_TRUE(bool(buf)) << guard.files[i];
    llvm::LLVMContext ctx;
    auto mod_or_err = llvm::parseBitcodeFile((*buf)->getMemBufferRef(), ctx);
    ASSERT_TRUE(bool(mod_or_err)) << llvm::toString(mod_or_err.takeError());
    for(llvm::Function& fn : **mod_or_err)
    {
      if(fn.isDeclaration())
        continue;
      if(fn.getName().contains("CrossTarget1$box_run_"))
        target1_guid = fn.getGUID();
      else if(fn.getName().contains("CrossTarget2$box_run_"))
        target2_guid = fn.getGUID();
      else if(fn.getName().contains("CrossNoAllocImpl1$box_get_"))
        noalloc_impl1_guid = fn.getGUID();
      else if(fn.getName().contains("CrossScalarBare1$get"))
        scalar_bare1_guid = fn.getGUID();
      else if(fn.getName().contains("CrossNoAllocMergedBefore$box_peer_") ||
        fn.getName().contains("CrossNoAllocImpl5$box_get_") ||
        fn.getName().contains("CrossNoAllocMergedAfter$box_peer_"))
      {
        if(fn.size() > 1)
        {
          multi_block_merged_defs++;
          noalloc_merged_guid = fn.getGUID();
        }
      }
      else if(fn.getName().contains("CrossMixedNoAlloc$box_mix_"))
        mixed_noalloc_guid = fn.getGUID();
      else if(fn.getName().contains("CrossMixedPlain1$box_mix_"))
        mixed_plain1_guid = fn.getGUID();
    }
  }
  ASSERT_NE(0u, target1_guid);
  ASSERT_NE(0u, target2_guid);
  ASSERT_NE(0u, noalloc_impl1_guid);
  ASSERT_NE(0u, noalloc_merged_guid);
  ASSERT_NE(0u, scalar_bare1_guid);
  ASSERT_EQ(1u, multi_block_merged_defs);
  ASSERT_NE(0u, mixed_noalloc_guid);
  ASSERT_NE(0u, mixed_plain1_guid);

  for(size_t i = 0; i < guard.count; i++)
  {
    auto buf = llvm::MemoryBuffer::getFile(guard.files[i]);
    ASSERT_TRUE(bool(buf)) << guard.files[i];
    auto idx_or_err = llvm::getModuleSummaryIndex((*buf)->getMemBufferRef());
    ASSERT_TRUE(bool(idx_or_err)) << llvm::toString(idx_or_err.takeError());
    llvm::LLVMContext ctx;
    auto mod_or_err = llvm::parseBitcodeFile((*buf)->getMemBufferRef(), ctx);
    ASSERT_TRUE(bool(mod_or_err)) << llvm::toString(mod_or_err.takeError());

    auto summary_always_inline = [&](const llvm::Function& fn) -> bool
    {
      llvm::ValueInfo vi = (*idx_or_err)->getValueInfo(fn.getGUID());
      if(!vi || vi.getSummaryList().empty())
        return false;
      auto* fs = llvm::dyn_cast<llvm::FunctionSummary>(
        vi.getSummaryList().front().get());
      return (fs != nullptr) && fs->fflags().AlwaysInline;
    };

    auto count_edges = [&](const llvm::Function& fn,
      llvm::GlobalValue::GUID guid) -> unsigned
    {
      llvm::ValueInfo vi = (*idx_or_err)->getValueInfo(fn.getGUID());
      EXPECT_TRUE(bool(vi));
      if(!vi || vi.getSummaryList().empty())
        return 0;
      auto* fs = llvm::dyn_cast<llvm::FunctionSummary>(
        vi.getSummaryList().front().get());
      EXPECT_NE(nullptr, fs);
      if(fs == nullptr)
        return 0;
      unsigned edges = 0;
      for(const auto& edge : fs->calls())
      {
        if(edge.first.getGUID() == guid)
          edges++;
      }
      return edges;
    };

    for(llvm::GlobalVariable& gv : (*mod_or_err)->globals())
      EXPECT_EQ(nullptr, gv.getMetadata(PONY_MD_NOALLOC_VIRTUAL_TARGETS));

    if(llvm::NamedMDNode* lists =
      (*mod_or_err)->getNamedMetadata(PONY_MD_CALL_TARGETS))
    {
      for(const llvm::MDNode* node : lists->operands())
      {
        for(unsigned k = 1; k < node->getNumOperands(); k += 2)
        {
          llvm::StringRef sym =
            llvm::cast<llvm::MDString>(node->getOperand(k))->getString();
          EXPECT_FALSE(sym.contains("CrossNoAllocImpl1")) << sym.str();
          EXPECT_FALSE(sym.contains("CrossMixedNoAlloc")) << sym.str();
        }
      }
    }

    for(llvm::Function& fn : **mod_or_err)
    {
      if(fn.isDeclaration())
        continue;

      for(llvm::Instruction& inst : llvm::instructions(fn))
      {
        if(auto* cb = llvm::dyn_cast<llvm::CallBase>(&inst))
          EXPECT_FALSE(cb->hasFnAttr(PONY_ATTR_NOALLOC_VIRTUAL_CALL));
      }

      llvm::StringRef name = fn.getName();

      if(name.contains("CrossNoAlloc") && name.contains("_apply_"))
      {
        checked_noalloc = true;
        EXPECT_TRUE(summary_always_inline(fn)) << name.str();
        EXPECT_FALSE(fn.hasFnAttribute(llvm::Attribute::AlwaysInline))
          << name.str();
      }
      else if(name.contains("CrossNoInline") && name.contains("_apply_"))
      {
        checked_noinline = true;
        EXPECT_TRUE(summary_always_inline(fn)) << name.str();
        EXPECT_TRUE(fn.hasFnAttribute(llvm::Attribute::NoInline))
          << name.str();
      }
      else if(name.contains("CrossNoInline") && name.contains("scalar_bare"))
      {
        checked_scalar_bare = true;
        EXPECT_FALSE(summary_always_inline(fn)) << name.str();
        EXPECT_TRUE(fn.hasFnAttribute(llvm::Attribute::NoInline))
          << name.str();
      }
      else if(name.contains("CrossScalarBare1$get"))
      {
        checked_scalar_bare_vt = true;
        EXPECT_FALSE(summary_always_inline(fn)) << name.str();
        EXPECT_TRUE(fn.hasFnAttribute(llvm::Attribute::NoInline))
          << name.str();
      }
      else if(name.contains("CrossNoInline$box__inner_"))
      {
        checked_inner = true;
        EXPECT_TRUE(summary_always_inline(fn)) << name.str();
      }
      else if(name.contains("CrossTarget1$box_run_"))
      {
        checked_target = true;
        EXPECT_TRUE(summary_always_inline(fn)) << name.str();
        EXPECT_FALSE(fn.hasFnAttribute(llvm::Attribute::AlwaysInline))
          << name.str();
      }
      else if(name.contains("CrossNoAllocImpl1$box_get_"))
      {
        checked_noalloc_target = true;
        EXPECT_TRUE(summary_always_inline(fn)) << name.str();
        EXPECT_FALSE(fn.hasFnAttribute(PONY_ATTR_VIRTUAL_TARGET))
          << name.str();
      }
      else if(fn.getGUID() == noalloc_merged_guid)
      {
        checked_noalloc_merged = true;
        EXPECT_TRUE(summary_always_inline(fn)) << name.str();
      }
      else if(name.contains("NeedsFFIPrim") && name.contains("_m_"))
      {
        checked_needs_ffi = true;
        EXPECT_TRUE(fn.hasFnAttribute(PONY_ATTR_NEEDS_FFI)) << name.str();
        EXPECT_FALSE(summary_always_inline(fn)) << name.str();
      }
      else if(name.contains("Caller$box__run_noalloc_trait_"))
      {
        checked_noalloc_trait_edges = true;
        EXPECT_EQ(1u, count_edges(fn, noalloc_impl1_guid));
        EXPECT_EQ(1u, count_edges(fn, noalloc_merged_guid));
        bool has_noalloc_indirect = false;
        for(llvm::Instruction& inst : llvm::instructions(fn))
        {
          if(auto* cb = llvm::dyn_cast<llvm::CallBase>(&inst))
          {
            if(cb->isIndirectCall() && cb->hasFnAttr(PONY_ATTR_NOALLOC))
              has_noalloc_indirect = true;
          }
        }
        EXPECT_TRUE(has_noalloc_indirect);
      }
      else if(name.contains("Caller$box__run_mixed_"))
      {
        checked_mixed_edges = true;
        EXPECT_EQ(1u, count_edges(fn, mixed_noalloc_guid));
        EXPECT_EQ(1u, count_edges(fn, mixed_plain1_guid));
      }
      else if(name.contains("Caller$box__run_scalar_bare_"))
      {
        checked_scalar_bare_edges = true;
        EXPECT_EQ(0u, count_edges(fn, scalar_bare1_guid));
      }
      else if(name.contains("Caller$box__run_"))
      {
        checked_caller_edges = true;
        EXPECT_EQ(1u, count_edges(fn, target1_guid));
        EXPECT_EQ(1u, count_edges(fn, target2_guid));
      }
      else if(name.contains("CrossWrapper$box__run_op_"))
      {
        checked_same_mod_edges = true;
        EXPECT_EQ(1u, count_edges(fn, target1_guid));
      }
    }
  }

  EXPECT_TRUE(checked_noalloc);
  EXPECT_TRUE(checked_noinline);
  EXPECT_TRUE(checked_scalar_bare);
  EXPECT_TRUE(checked_scalar_bare_vt);
  EXPECT_TRUE(checked_inner);
  EXPECT_TRUE(checked_target);
  EXPECT_TRUE(checked_noalloc_target);
  EXPECT_TRUE(checked_noalloc_merged);
  EXPECT_TRUE(checked_noalloc_trait_edges);
  EXPECT_TRUE(checked_mixed_edges);
  EXPECT_TRUE(checked_scalar_bare_edges);
  EXPECT_TRUE(checked_caller_edges);
  EXPECT_TRUE(checked_same_mod_edges);
  EXPECT_TRUE(checked_needs_ffi);
}

TEST_F(NoAllocLTOTest, CodegenKeepsNoAllocFunctionsForTheCheck)
{
  const char* src =
    "primitive P\n"
    "  fun \\noalloc\\ marked(x: U32): U32 => x\n"
    "  fun not_marked(x: U32): U32 => x\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.marked(1)\n"
    "    P.not_marked(1)";

  opt.release = true;
  TEST_COMPILE(src);
  ASSERT_TRUE(pony_specific_opt(compile));

  auto module = llvm::unwrap(compile->module);
  llvm::SmallVector<llvm::GlobalValue*, 8> used;
  llvm::collectUsedGlobalVariables(*module, used, true);
  size_t marked = 0;

  for(auto value : used)
  {
    // LTO doesn't internalize a function that is in the list itself, so the
    // function would stay in the program.
    auto table = llvm::dyn_cast<llvm::GlobalVariable>(value);
    ASSERT_NE(nullptr, table);

    if(table->getMetadata("pony.noalloc.methods") == nullptr)
      continue;

    for(auto& entry : table->getInitializer()->operands())
    {
      EXPECT_FALSE(entry->getName().contains("not_marked"));
      marked++;
    }
  }

  EXPECT_LT(0u, marked);
}

TEST_F(NoAllocLTOTest, NoAllocBareIntersectionDoesNotMarkUnrelatedSubtype)
{
  // Calling a bare method on (T & I) or (I & T) must not mark the forwarding
  // method on NotT, which satisfies I but does not implement T
  // (ponylang/ponyc#8692). NotT.@m has a different mangled signature from
  // T.@m / I.@m so it emits a forwarding method.
  for(const char* type : {"(T & I)", "(I & T)"})
  {
    for(bool both_first : {true, false})
    {
      SCOPED_TRACE(std::string("direct-alloc ") + type +
        (both_first ? " both_first" : " i_first"));
      std::string calls = both_first
        ? "    P.both(HasT)\n    P.on_i(NotT)\n"
        : "    P.on_i(NotT)\n    P.both(HasT)\n";
      std::string src =
        "trait T\n"
        "  fun \\noalloc\\ @m(a: U128): String\n"
        "\n"
        "interface I\n"
        "  fun @m(a: U128): String\n"
        "\n"
        "class HasT is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: U128): String => \"ok\"\n"
        "\n"
        "class NotT\n"
        "  new create() => None\n"
        "  fun @m(a: (U128 | None)): String => String\n"
        "\n"
        "primitive P\n"
        "  fun both(x: " + std::string(type) + "): String => x.m(1)\n"
        "  fun on_i(x: I): String => x.m(1)\n"
        "\n"
        "actor Main\n"
        "  new create(env: Env) =>\n" + calls;

      opt.release = true;
      TEST_COMPILE(src.c_str());
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }
  }

  // Direct allocation with a tagged-pointer parameter conversion on 64-bit.
  for(const char* type : {"(T & I)", "(I & T)"})
  {
    SCOPED_TRACE(std::string("tagged-param ") + type);
    std::string types =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U32): String\n"
      "\n"
      "interface I\n"
      "  fun @m(a: U32): String\n"
      "\n"
      "class HasT is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U32): String => \"ok\"\n"
      "\n"
      "class NotT\n"
      "  new create() => None\n"
      "  fun @m(a: (U32 | None)): String => String\n"
      "\n";

    std::string good = types +
      "primitive P\n"
      "  fun both(x: " + std::string(type) + "): String => x.m(1)\n"
      "  fun on_i(x: I): String => x.m(1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.both(HasT)\n"
      "    P.on_i(NotT)";

    opt.release = true;
    TEST_COMPILE(good.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();

    std::string bad = types +
      "primitive P\n"
      "  fun \\noalloc\\ f(x: I): String => on_i(x)\n"
      "  fun on_i(x: I): String => x.m(1)\n"
      "  fun both(x: " + std::string(type) + "): String => x.m(1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.both(HasT)\n"
      "    P.f(HasT)\n"
      "    P.f(NotT)";

    opt.release = true;
    TEST_COMPILE(bad.c_str());
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_are_behind_virtual_calls()) << errors_text();
  }

  // Escaping parameter box in NotT.@m (cannot be stack-promoted).
  for(const char* type : {"(T & I)", "(I & T)"})
  {
    SCOPED_TRACE(std::string("escaping-param-box ") + type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(h: Holder ref, a: U128): U32\n"
      "\n"
      "interface I\n"
      "  fun @m(h: Holder ref, a: U128): U32\n"
      "\n"
      "class Holder\n"
      "  var x: Any val = None\n"
      "  new create() => None\n"
      "\n"
      "class HasT is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(h: Holder ref, a: U128): U32 => 1\n"
      "\n"
      "class NotT\n"
      "  new create() => None\n"
      "  fun @m(h: Holder ref, a: (U128 | None)): U32 =>\n"
      "    h.x = a\n"
      "    0\n"
      "\n"
      "primitive P\n"
      "  fun both(x: " + std::string(type) + ", h: Holder ref): U32 =>\n"
      "    x.m(h, 1)\n"
      "  fun on_i(x: I, h: Holder ref): U32 => x.m(h, 1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let h = Holder\n"
      "    P.both(HasT, h)\n"
      "    P.on_i(NotT, h)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* type : {"(T & I)", "(I & T)"})
  {
    SCOPED_TRACE(std::string("ffi-call ") + type);
    std::string src =
      "use @pony_os_errno[I32]()\n"
      "\n"
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128): I32\n"
      "\n"
      "interface I\n"
      "  fun @m(a: U128): I32\n"
      "\n"
      "class HasT is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U128): I32 => 0\n"
      "\n"
      "class NotT\n"
      "  new create() => None\n"
      "  fun @m(a: (U128 | None)): I32 => @pony_os_errno()\n"
      "\n"
      "primitive P\n"
      "  fun both(x: " + std::string(type) + "): I32 => x.m(1)\n"
      "  fun on_i(x: I): I32 => x.m(1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.both(HasT)\n"
      "    P.on_i(NotT)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* type : {"(T & I)", "(I & T)"})
  {
    SCOPED_TRACE(std::string("bare-lambda ") + type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(f: @{(U64): U64}, a: U128, b: U64): U64\n"
      "\n"
      "interface I\n"
      "  fun @m(f: @{(U64): U64}, a: U128, b: U64): U64\n"
      "\n"
      "class HasT is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(f: @{(U64): U64}, a: U128, b: U64): U64 => b\n"
      "\n"
      "class NotT\n"
      "  new create() => None\n"
      "  fun @m(f: @{(U64): U64}, a: (U128 | None), b: U64): U64 => f(b)\n"
      "\n"
      "primitive P\n"
      "  fun both(x: " + std::string(type) + ", f: @{(U64): U64}): U64 =>\n"
      "    x.m(f, 1, 2)\n"
      "  fun on_i(x: I, f: @{(U64): U64}): U64 => x.m(f, 1, 2)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let cb: @{(U64): U64} = @{(x: U64): U64 => x + 1}\n"
      "    P.both(HasT, cb)\n"
      "    P.on_i(NotT, cb)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // NotT implements the \noalloc\ trait Key, which has the signature of T. Its
  // methods for other callers can allocate.
  for(const char* type : {"(T & I)", "(I & T)"})
  {
    SCOPED_TRACE(std::string("converts-like-leak ") + type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128, b: (U32, String)): U32\n"
      "\n"
      "trait Key\n"
      "  fun \\noalloc\\ @m(a: U128, b: (U32, String)): U32\n"
      "\n"
      "interface I\n"
      "  fun @m(a: U128, b: (U32, (String | Array[U8] val))): U32\n"
      "\n"
      "class HasT is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U128,\n"
      "    b: (U32, (String | Array[U8] val))): U32 => 1\n"
      "\n"
      "class NotT is Key\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | None),\n"
      "    b: (U32, (String | Array[U8] val))): U32 => 1\n"
      "\n"
      "primitive P\n"
      "  fun both(x: " + std::string(type) + ",\n"
      "    b: (String | Array[U8] val)): U32 =>\n"
      "    g[" + std::string(type) + "](x, b)\n"
      "  fun g[X: I ref](x: X, b: (String | Array[U8] val)): U32 =>\n"
      "    x.m(1, (2, b))\n"
      "  fun on_key(x: Key): U32 => x.m(1, (2, \"k\"))\n"
      "  fun on_i(x: I, b: (String | Array[U8] val)): U32 => x.m(1, (2, b))\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let arr: Array[U8] val = recover Array[U8] end\n"
      "    P.on_key(NotT)\n"
      "    P.both(HasT, arr)\n"
      "    P.on_i(NotT, arr)";

    opt.release = true;
    TEST_COMPILE(src.c_str());

    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Reject a \noalloc\ caller calling I.@m via a non-\noalloc\ helper
  // when NotT is reachable, even if both(x: (T & I)) is also called.
  {
    SCOPED_TRACE("negative control");
    const char* src =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128): String\n"
      "\n"
      "interface I\n"
      "  fun @m(a: U128): String\n"
      "\n"
      "class HasT is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U128): String => \"ok\"\n"
      "\n"
      "class NotT\n"
      "  new create() => None\n"
      "  fun @m(a: (U128 | None)): String => String\n"
      "\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: I): String => on_i(x)\n"
      "  fun on_i(x: I): String => x.m(1)\n"
      "  fun both(x: (T & I)): String => x.m(1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.both(HasT)\n"
      "    P.f(HasT)\n"
      "    P.f(NotT)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_are_behind_virtual_calls()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocIntersectionOrderAndSpecificity)
{
  // (T1 & T2) and (T2 & T1) where T2 takes a wider parameter (String | None)
  // than T1's String must behave identically in both orders. Concrete classes
  // take (U128 | None) so forwarding boxes U128 and \noalloc\ must come from
  // the intersection.
  for(const char* type : {"(T1 & T2)", "(T2 & T1)"})
  {
    SCOPED_TRACE(std::string("two-noalloc-traits ") + type);
    std::string types =
      "trait T1\n"
      "  fun \\noalloc\\ @m(a: U128, b: String): String\n"
      "\n"
      "trait T2\n"
      "  fun \\noalloc\\ @m(a: U128, b: (String | None)): String\n"
      "\n";
    std::string calls;

    for(const char* name : {"C1", "C2", "C3", "C4", "C5"})
    {
      types += std::string("class ") + name + " is (T1 & T2)\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None), b: (String | None)): String =>\n"
        "    match a | let n: U128 => \"ok\" else \"no\" end\n"
        "\n";
      calls += std::string("    P.run(") + name + ", None)\n";
    }

    std::string src = types +
      "primitive P\n"
      "  fun \\noalloc\\ run(x: " + std::string(type) +
      ", n: None): String =>\n"
      "    g(x, n)\n"
      "  fun g(x: " + std::string(type) + ", n: None): String =>\n"
      "    x.m(1, n)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + calls;

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // (T1 & I) and (I & T1) where non-\noalloc\ I returns String and \noalloc\ T1
  // returns (String | None): calling through a generic I-constrained helper
  // from a non-\noalloc\ caller must compile cleanly in both orders without
  // leaking \noalloc\ onto OnlyI.
  for(const char* type : {"(T1 & I)", "(I & T1)"})
  {
    SCOPED_TRACE(std::string("more-specific-interface ") + type);
    std::string src =
      "use @pony_os_errno[I32]()\n"
      "\n"
      "trait T1\n"
      "  fun \\noalloc\\ @m(a: U128): (String | None)\n"
      "\n"
      "interface I\n"
      "  fun @m(a: U128): String\n"
      "\n"
      "class C is T1\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U128): String => \"ok\"\n"
      "\n"
      "class OnlyI\n"
      "  new create() => None\n"
      "  fun @m(a: (U128 | None)): String =>\n"
      "    @pony_os_errno()\n"
      "    \"bad\"\n"
      "\n"
      "primitive P\n"
      "  fun run(x: " + std::string(type) + "): String =>\n"
      "    g[" + std::string(type) + "](x)\n"
      "  fun g[X: I ref](x: X): String => x.m(1)\n"
      "  fun on_i(x: I): String => x.m(1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.run(C)\n"
      "    P.on_i(OnlyI)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // ((T1 & T2) | T3) and ((T2 & T1) | T3) where T2 matches T3's parameter
  // type must accept a \noalloc\ caller in both member orders.
  for(const char* type : {"((T1 & T2) | T3)", "((T2 & T1) | T3)"})
  {
    SCOPED_TRACE(std::string("union-nested-two-noalloc ") + type);
    std::string types =
      "trait T1\n"
      "  fun \\noalloc\\ @m(a: (U32, U128)): U32\n"
      "\n"
      "trait T2\n"
      "  fun \\noalloc\\ @m(a: (U32, (U128 | None))): U32\n"
      "\n"
      "trait T3\n"
      "  fun \\noalloc\\ @m(a: (U32, (U128 | None))): U32\n"
      "\n";
    std::string calls;

    for(const char* name : {"C1", "C2", "C3"})
    {
      types += std::string("class ") + name + " is (T1 & T2)\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: Any val): U32 => 1\n"
        "\n";
      calls += std::string("    P.f(") + name + ", None)\n";
    }

    for(const char* name : {"C4", "C5"})
    {
      types += std::string("class ") + name + " is T3\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: Any val): U32 => 2\n"
        "\n";
      calls += std::string("    P.f(") + name + ", None)\n";
    }

    std::string src = types +
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + std::string(type) + ", n: None): U32 =>\n"
      "    x.m((7, n))\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + calls;

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocUnionWithOneNoAllocMemberDoesNotMarkOther)
{
  // A union (T | I) or (I | T) must not mark methods \noalloc\ when not every
  // member guarantees \noalloc\ without boxing (ponylang/ponyc#8692).
  for(const char* type : {"(T | I)", "(I | T)"})
  {
    SCOPED_TRACE(std::string("result-box ") + type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U32): (String | U128)\n"
      "\n"
      "interface I\n"
      "  fun @m(a: U32): (String | U128)\n"
      "\n"
      "class HasT is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U32): String => \"a\"\n"
      "\n"
      "class NotT\n"
      "  new create() => None\n"
      "  fun @m(a: U32): U128 => 1\n"
      "\n"
      "primitive P\n"
      "  fun u(x: " + std::string(type) + "): (String | U128) => x.m(1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.u(HasT)\n"
      "    P.u(NotT)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Parameter boxing on a union of two \noalloc\ traits whose signatures
  // disagree on boxing.
  for(const char* type : {"(T | U)", "(U | T)"})
  {
    SCOPED_TRACE(std::string("param-box ") + type);
    std::string types =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128): (U128 | String)\n"
      "\n"
      "trait U\n"
      "  fun \\noalloc\\ @m(a: (U128 | String)): (U128 | String)\n"
      "\n"
      "class C1 is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U128): (U128 | String) => \"a\"\n"
      "\n"
      "class C2 is U\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | String)): (U128 | String) => a\n"
      "\n";

    // Non-\noalloc\ caller passes even though C2 returns the boxed parameter
    // (preventing stack promotion).
    std::string non_noalloc = types +
      "primitive P\n"
      "  fun u(x: " + std::string(type) + "): (U128 | String) => x.m(1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.u(C1)\n"
      "    P.u(C2)";

    opt.release = true;
    TEST_COMPILE(non_noalloc.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();

    // Negative control: \noalloc\ caller via non-\noalloc\ helper on (T | U)
    // is rejected when U's parameter conversion boxes U128.
    std::string bad_noalloc = types +
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + std::string(type) + "): (U128 | String) =>\n"
      "    g(x)\n"
      "  fun g(x: " + std::string(type) + "): (U128 | String) => x.m(1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C1)\n"
      "    P.f(C2)";

    opt.release = true;
    TEST_COMPILE(bad_noalloc.c_str());
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_are_behind_virtual_calls()) << errors_text();
  }

  // Regular (non-bare) method on (T | I) where I is not \noalloc\. NotT1..4
  // take (U128 | None) so they emit forwarding methods for (T | I).m(U128).
  for(const char* type : {"(T | I)", "(I | T)"})
  {
    SCOPED_TRACE(std::string("non-bare ") + type);
    std::string types =
      "trait T\n"
      "  fun \\noalloc\\ m(a: U128): String\n"
      "\n"
      "interface I\n"
      "  fun m(a: U128): String\n"
      "\n"
      "class HasT is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: U128): String => \"ok\"\n"
      "\n";
    std::string calls = "    P.u(HasT)\n";
    std::string bad_calls = "    P.f(HasT)\n";

    // Use 5 subtypes so the call goes through the vtable.
    for(const char* name : {"NotT1", "NotT2", "NotT3", "NotT4"})
    {
      types += std::string("class ") + name + "\n"
        "  new create() => None\n"
        "  fun m(a: (U128 | None)): String => String\n"
        "\n";
      calls += std::string("    P.u(") + name + ")\n";
      bad_calls += std::string("    P.f(") + name + ")\n";
    }

    std::string good = types +
      "primitive P\n"
      "  fun u(x: " + std::string(type) + "): String => x.m(1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + calls;

    opt.release = true;
    TEST_COMPILE(good.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();

    std::string bad = types +
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + std::string(type) + "): String => g(x)\n"
      "  fun g(x: " + std::string(type) + "): String => x.m(1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + bad_calls;

    opt.release = true;
    TEST_COMPILE(bad.c_str());
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_are_behind_virtual_calls()) << errors_text();
  }

  // An undecided iftype guard on a union or intersection member must not emit
  // a compile error when checking \noalloc\, even when a specialization
  // carries \noalloc\, and must behave identically in any member order.
  for(bool spec_noalloc : {false, true})
  {
    std::string spec = spec_noalloc
      ? "  fun \\noalloc\\ @m(a: U32): U32 iftype A <: LoopI => a\n"
      : "  fun @m(a: U32): U32 iftype A <: LoopI => a\n";

    for(const char* type : {
      "(T | U[GrowBare[U8]])",
      "(U[GrowBare[U8]] | T)",
      "(U[GrowBare[U8]] | I)",
      "(I | U[GrowBare[U8]])",
      "((I & U[GrowBare[U8]] & T) | T2)"})
    {
      SCOPED_TRACE(std::string("undecided-iftype ") +
        (spec_noalloc ? "noalloc-spec " : "plain-spec ") + type);
      std::string src =
        "class W[X]\n"
        "interface LoopI\n"
        "  fun f(): LoopI\n"
        "class GrowBare[X]\n"
        "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
        "\n"
        "interface I\n"
        "  fun @m(a: U32): U32\n"
        "\n"
        "trait T\n"
        "  fun \\noalloc\\ @m(a: U32): U32\n"
        "\n"
        "trait T2\n"
        "  fun \\noalloc\\ @m(a: U32): U32\n"
        "\n"
        "trait U[A]\n" + spec +
        "  fun @m(a: U32): U32 => a\n"
        "\n"
        "class C is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: U32): U32 => a\n"
        "\n"
        "primitive P\n"
        "  fun run(x: (" + std::string(type) + " | None)): U32 =>\n"
        "    match x\n"
        "    | let y: " + std::string(type) + " => y.m(1)\n"
        "    else\n"
        "      0\n"
        "    end\n"
        "\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.run(None)";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }
  }

  // A method-level type argument with an undecided iftype guard must not
  // report a compile error when checking \noalloc\ on a union.
  for(const char* type : {"(T | U)", "(U | T)"})
  {
    SCOPED_TRACE(std::string("method-typearg undecided-iftype ") + type);
    std::string src =
      "class W[X]\n"
      "interface LoopI\n"
      "  fun f(): LoopI\n"
      "class GrowBare[X]\n"
      "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
      "\n"
      "trait T\n"
      "  fun \\noalloc\\ @m[Z](a: U32): U32\n"
      "\n"
      "trait U\n"
      "  fun \\noalloc\\ @m[Z](a: U32): U32 iftype Z <: LoopI => a\n"
      "  fun @m[Z](a: U32): U32 => a\n"
      "\n"
      "primitive P\n"
      "  fun run(x: (" + std::string(type) + " | None)): U32 =>\n"
      "    match x\n"
      "    | let y: " + std::string(type) + " => y.m[GrowBare[U8]](1)\n"
      "    else\n"
      "      0\n"
      "    end\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.run(None)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // An undecided iftype guard precedes a \noalloc\ specialization, and the
  // guarded specialization isn't \noalloc\. No type implements U, so the call
  // only runs methods that don't allocate.
  {
    SCOPED_TRACE("undecided non-noalloc spec before noalloc spec");
    std::string utypes =
      "class W[X]\n"
      "interface LoopI\n"
      "  fun f(): LoopI\n"
      "class GrowBare[X]\n"
      "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
      "\n"
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128): U32\n"
      "\n"
      "trait U[A]\n"
      "  fun @m(a: U128): U32 iftype A <: LoopI => 0\n"
      "  fun \\noalloc\\ @m(a: U128): U32 iftype A <: Any => 1\n"
      "  fun @m(a: U128): U32 => 2\n"
      "\n";
    std::string ucalls;

    for(const char* name : {"C1", "C2", "C3", "C4", "C5"})
    {
      utypes += std::string("class ") + name + " is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None)): U32 =>\n"
        "    match a | let n: U128 => 1 else 0 end\n"
        "\n";
      ucalls += std::string("    P.f(") + name + ", 1)\n";
    }

    std::string src = utypes +
      "primitive P\n"
      "  fun \\noalloc\\ f(x: (T | U[GrowBare[U8]]), n: U128): U32 =>\n"
      "    g(x, n)\n"
      "  fun g(x: (T | U[GrowBare[U8]]), n: U128): U32 => x.m(n)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + ucalls;

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocUnionOfTwoNoAllocTraitsPasses)
{
  // Both T1 and T2 guarantee \noalloc\ without boxing for @m(U128): U32, so
  // (T1 | T2)'s method is marked \noalloc\ and the vtable call passes.
  std::string types =
    "trait T1\n"
    "  fun \\noalloc\\ @m(a: U128): U32\n"
    "\n"
    "trait T2\n"
    "  fun \\noalloc\\ @m(a: U128): U32\n"
    "\n";
  std::string calls;

  for(const char* name : {"C1", "C2", "C3"})
  {
    types += std::string("class ") + name + " is T1\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | None)): U32 =>\n"
      "    match a | let n: U128 => 1 else 0 end\n"
      "\n";
    calls += std::string("    P.f(") + name + ", 1)\n";
  }

  for(const char* name : {"C4", "C5"})
  {
    types += std::string("class ") + name + " is T2\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | None)): U32 =>\n"
      "    match a | let n: U128 => 2 else 1 end\n"
      "\n";
    calls += std::string("    P.f(") + name + ", 1)\n";
  }

  std::string src = types +
    "primitive P\n"
    "  fun \\noalloc\\ f(x: (T1 | T2), n: U128): U32 => g(x, n)\n"
    "  fun g(x: (T1 | T2), n: U128): U32 => x.m(n)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n" + calls;

  opt.release = true;
  TEST_COMPILE(src.c_str());
  EXPECT_FALSE(run_noalloc_check()) << errors_text();

  {
    SCOPED_TRACE("fun tag union");
    std::string ttypes =
      "trait T1\n"
      "  fun \\noalloc\\ tag m(a: U128): U32\n"
      "\n"
      "trait T2\n"
      "  fun \\noalloc\\ tag m(a: U128): U32\n"
      "\n";
    std::string tcalls;

    for(const char* name : {"A1", "A2", "A3"})
    {
      ttypes += std::string("class ") + name + " is T1\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ tag m(a: (U128 | None)): U32 =>\n"
        "    match a | let n: U128 => 1 else 0 end\n"
        "\n";
      tcalls += std::string("    P.f(") + name + ", 1)\n";
    }

    for(const char* name : {"A4", "A5"})
    {
      ttypes += std::string("class ") + name + " is T2\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ tag m(a: (U128 | None)): U32 =>\n"
        "    match a | let n: U128 => 2 else 1 end\n"
        "\n";
      tcalls += std::string("    P.f(") + name + ", 1)\n";
    }

    std::string tsrc = ttypes +
      "primitive P\n"
      "  fun \\noalloc\\ f(x: (T1 tag | T2 tag), n: U128): U32 => g(x, n)\n"
      "  fun g(x: (T1 tag | T2 tag), n: U128): U32 => x.m(n)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + tcalls;

    opt.release = true;
    TEST_COMPILE(tsrc.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // A union combining a `fun \noalloc\ tag` trait and an actor with `be
  // \noalloc\` must still reject a \noalloc\ caller with "a message send".
  {
    SCOPED_TRACE("fun tag and actor be union");
    std::string btypes =
      "trait T\n"
      "  fun \\noalloc\\ tag m(): None\n"
      "\n"
      "actor Act\n"
      "  new create() => None\n"
      "  be \\noalloc\\ m() => while true do let _: U32 = 0 end\n"
      "\n";
    std::string bcalls = "    P.f(Act)\n";

    for(const char* name : {"B1", "B2", "B3", "B4"})
    {
      btypes += std::string("class ") + name + " is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ tag m(): None => while true do let _: U32 = 0 end\n"
        "\n";
      bcalls += std::string("    P.f(") + name + ")\n";
    }

    std::string bsrc = btypes +
      "primitive P\n"
      "  fun \\noalloc\\ f(x: (T tag | Act)): None => g(x)\n"
      "  fun g(x: (T tag | Act)): None => x.m()\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + bcalls;

    opt.release = true;
    TEST_COMPILE(bsrc.c_str());
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_report("a message send")) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocUnionOfIntersections)
{
  // Intersection-inside-union: when one branch's \noalloc\ trait boxes the
  // union's result type, a non-\noalloc\ caller must pass in every branch and
  // member order.
  for(const char* type : {
    "((T1 & I) | (T2 & I))",
    "((I & T1) | (I & T2))",
    "((T2 & I) | (T1 & I))",
    "((I & T2) | (I & T1))"})
  {
    SCOPED_TRACE(std::string("boxing ") + type);
    std::string src =
      "trait T1\n"
      "  fun \\noalloc\\ @m(a: U32): (String | U128)\n"
      "\n"
      "trait T2\n"
      "  fun \\noalloc\\ @m(a: U32): U128\n"
      "\n"
      "interface I\n"
      "  fun @m(a: U32): (String | U128)\n"
      "\n"
      "class C1 is T1\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U32): String => \"a\"\n"
      "\n"
      "class C2 is T2\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U32): U128 => 1\n"
      "\n"
      "primitive P\n"
      "  fun u(x: " + std::string(type) + "): (String | U128) => x.m(1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.u(C1)\n"
      "    P.u(C2)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // When every union branch has an intersection member guaranteeing
  // \noalloc\ without boxing, a \noalloc\ caller passes in every member order.
  for(const char* type : {
    "((T1 & I) | (T2 & I))",
    "((I & T1) | (I & T2))",
    "((T1 & I) | (I & T2))",
    "((I & T1) | (T2 & I))"})
  {
    SCOPED_TRACE(std::string("valid ") + type);
    std::string types =
      "trait T1\n"
      "  fun \\noalloc\\ @m(a: U128): U32\n"
      "\n"
      "trait T2\n"
      "  fun \\noalloc\\ @m(a: U128): U32\n"
      "\n"
      "interface I\n"
      "  fun @m(a: U128): U32\n"
      "\n";
    std::string calls;

    for(const char* name : {"C1", "C2", "C3"})
    {
      types += std::string("class ") + name + " is T1\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None)): U32 =>\n"
        "    match a | let n: U128 => 1 else 0 end\n"
        "\n";
      calls += std::string("    P.f(") + name + ", 1)\n";
    }

    for(const char* name : {"C4", "C5"})
    {
      types += std::string("class ") + name + " is T2\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None)): U32 =>\n"
        "    match a | let n: U128 => 2 else 1 end\n"
        "\n";
      calls += std::string("    P.f(") + name + ", 1)\n";
    }

    std::string src = types +
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + std::string(type) + ", n: U128): U32 =>\n"
      "    g(x, n)\n"
      "  fun g(x: " + std::string(type) + ", n: U128): U32 => x.m(n)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + calls;

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Union of intersections with incomparable \noalloc\ bare signatures (using
  // reference types for 32-bit portability, and U128 -> (U128 | None) so
  // forwarding boxes U128).
  for(const char* type : {
    "((T1 & I) | (T2 & I))",
    "((I & T1) | (I & T2))",
    "((T2 & I) | (T1 & I))"})
  {
    SCOPED_TRACE(std::string("incomparable-branches ") + type);
    std::string types =
      "trait T1\n"
      "  fun \\noalloc\\ @m(k: U128, a: (String | None)): (String | None)\n"
      "\n"
      "trait T2\n"
      "  fun \\noalloc\\ @m(k: U128, a: (String | Array[U8] val)):\n"
      "    (String | Array[U8] val)\n"
      "\n"
      "interface I\n"
      "  fun @m(k: U128, a: String): (String | None | Array[U8] val)\n"
      "\n";
    std::string calls;

    for(const char* name : {"C1", "C2", "C3"})
    {
      types += std::string("class ") + name + " is T1\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(k: (U128 | None), a: (String | None)): String =>\n"
        "    match k | let n: U128 => \"a\" else \"x\" end\n"
        "\n";
      calls += std::string("    P.f(") + name + ", 1)\n";
    }

    for(const char* name : {"C4", "C5"})
    {
      types += std::string("class ") + name + " is T2\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(k: (U128 | None), a: (String | Array[U8] val))\n"
        "    : String =>\n"
        "    match k | let n: U128 => \"b\" else \"y\" end\n"
        "\n";
      calls += std::string("    P.f(") + name + ", 1)\n";
    }

    std::string src = types +
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + std::string(type) + ", k: U128):\n"
      "    (String | None | Array[U8] val) =>\n"
      "    g(x, k)\n"
      "  fun g(x: " + std::string(type) + ", k: U128):\n"
      "    (String | None | Array[U8] val) =>\n"
      "    x.m(k, \"s\")\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + calls;

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // A union of an intersection with a non-\noalloc\ interface must not mark
  // the union method \noalloc\, and a \noalloc\ caller must be rejected.
  for(const char* type : {"((I1 & T) | I2)", "(I2 | (I1 & T))"})
  {
    SCOPED_TRACE(std::string("mixed-isect-union ") + type);
    std::string types =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128): String\n"
      "\n"
      "interface I1\n"
      "  fun @m(a: U128): String\n"
      "\n"
      "interface I2\n"
      "  fun @m(a: U128): String\n"
      "\n"
      "class HasT is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U128): String => \"ok\"\n"
      "\n"
      "class NotT\n"
      "  new create() => None\n"
      "  fun @m(a: (U128 | None)): String => String\n"
      "\n";

    std::string good = types +
      "primitive P\n"
      "  fun u(x: " + std::string(type) + "): String => x.m(1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.u(HasT)\n"
      "    P.u(NotT)";

    opt.release = true;
    TEST_COMPILE(good.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();

    std::string bad = types +
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + std::string(type) + "): String => u(x)\n"
      "  fun u(x: " + std::string(type) + "): String => x.m(1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(HasT)\n"
      "    P.f(NotT)";

    opt.release = true;
    TEST_COMPILE(bad.c_str());
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_are_behind_virtual_calls()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocIfdefExcludedLiteralInAnyCallOrder)
{
  // Methods of an object literal in an unselected ifdef branch emit only
  // llvm.trap(), so forwarding, direct, subordinate (fun tag via box), and
  // actor-behaviour methods on it must pass vtable calls (>= 5 concrete
  // subtypes) in any call order without needing an unrelated (T & I) call
  // (ponylang/ponyc#8695).
  for(bool excluded_first : {true, false})
  {
    SCOPED_TRACE(excluded_first ? "excluded first" : "excluded last");
    std::string names;
    std::string name_calls;

    for(const char* cname : {"Name1", "Name2", "Name3", "Name4", "Name5"})
    {
      names += std::string("class ") + cname + "\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: U128): String => \"abc\"\n"
        "  fun \\noalloc\\ @d(a: U128): U128 => a\n"
        "  fun \\noalloc\\ tag ping(): Any tag => this\n"
        "  fun \\noalloc\\ tag sub(): U32 => 2\n"
        "\n";
      name_calls += std::string("    Calls.name_fwd(") + cname + ", 7)\n" +
        "    Calls.name_direct(" + cname + ", 7)\n" +
        "    Calls.name_tag(" + cname + ")\n" +
        "    Calls.name_sub(" + cname + ")\n";
    }

    std::string left_out_calls =
      "    Calls.left_out_fwd(7)\n"
      "    Calls.left_out_direct(7)\n"
      "    Calls.left_out_be()\n"
      "    Calls.left_out_sub()\n";
    std::string calls = excluded_first
      ? (left_out_calls + name_calls)
      : (name_calls + left_out_calls);

    std::string src =
      "interface FwdI\n"
      "  fun @m(a: U128): (String | U128)\n"
      "\n"
      "interface DirectI\n"
      "  fun @d(a: U128): U128\n"
      "\n"
      "interface TagI\n"
      "  fun tag ping(): Any tag\n"
      "\n"
      "interface BoxSub\n"
      "  fun box sub(): U32\n"
      "\n" + names +
      "primitive Calls\n"
      "  fun \\noalloc\\ name_fwd(x: FwdI, n: U128): U32 => either_fwd(x, n)\n"
      "  fun either_fwd(x: FwdI, n: U128): U32 =>\n"
      "    match x.m(n)\n"
      "    | let s: String => 1\n"
      "    | let y: U128 => 2\n"
      "    end\n"
      "\n"
      "  fun \\noalloc\\ name_direct(x: DirectI, n: U128): U128 =>\n"
      "    either_direct(x, n)\n"
      "  fun either_direct(x: DirectI, n: U128): U128 => x.d(n)\n"
      "\n"
      "  fun \\noalloc\\ name_tag(x: TagI tag): Any tag => either_tag(x)\n"
      "  fun either_tag(x: TagI tag): Any tag => x.ping()\n"
      "\n"
      "  fun \\noalloc\\ name_sub(x: BoxSub box): U32 => either_sub(x)\n"
      "  fun either_sub(x: BoxSub box): U32 => x.sub()\n"
      "\n"
      "  fun left_out_fwd(n: U128): U32 =>\n"
      "    let x =\n"
      "      ifdef \"noalloc_undefined_flag\" then\n"
      "        object ref\n"
      "          fun @m(a: U128): U128 => a\n"
      "        end\n"
      "      else\n"
      "        return 0\n"
      "      end\n"
      "    name_fwd(x, n)\n"
      "\n"
      "  fun left_out_direct(n: U128): U128 =>\n"
      "    let x =\n"
      "      ifdef \"noalloc_undefined_flag\" then\n"
      "        object ref\n"
      "          fun @d(a: U128): U128 => a\n"
      "        end\n"
      "      else\n"
      "        return n\n"
      "      end\n"
      "    name_direct(x, n)\n"
      "\n"
      "  fun left_out_be(): None =>\n"
      "    let x =\n"
      "      ifdef \"noalloc_undefined_flag\" then\n"
      "        object\n"
      "          be ping() => None\n"
      "        end\n"
      "      else\n"
      "        return\n"
      "      end\n"
      "    either_tag(x)\n"
      "    None\n"
      "\n"
      "  fun left_out_sub(): U32 =>\n"
      "    let x =\n"
      "      ifdef \"noalloc_undefined_flag\" then\n"
      "        object ref\n"
      "          fun tag sub(): U32 => 1\n"
      "        end\n"
      "      else\n"
      "        return 0\n"
      "      end\n"
      "    let _ = x.sub()\n"
      "    either_sub(x)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + calls;

    opt.release = true;
    TEST_COMPILE(src.c_str());

    // The ifdef-excluded actor literal's `be ping` sender must emit
    // llvm.trap() instead of sending a message.
    auto* mod = llvm::unwrap(compile->module);
    bool found_be_sender = false;

    for(auto& fn : *mod)
    {
      if(fn.isDeclaration())
        continue;

      llvm::StringRef fname = fn.getName();

      if(fname.ends_with("tag_ping_o__send") && fname.starts_with("$"))
      {
        found_be_sender = true;
        EXPECT_TRUE(runtime_function_is_called_from("llvm.trap",
          fname.str().c_str())) << fname.str();
        EXPECT_FALSE(runtime_function_is_called_from("pony_sendv",
          fname.str().c_str())) << fname.str();
      }
    }

    EXPECT_TRUE(found_be_sender);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // In unoptimized IR, calling x.create() outside the ifdef must trap in the
  // actor literal's constructor sender.
  {
    SCOPED_TRACE("ifdef-excluded actor constructor sender traps");
    const char* newbe_src =
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let x =\n"
      "      ifdef \"noalloc_undefined_flag\" then\n"
      "        object\n"
      "          be ping() => None\n"
      "        end\n"
      "      else\n"
      "        return\n"
      "      end\n"
      "    let y = x.create()\n"
      "    y.ping()";

    opt.release = false;
    TEST_COMPILE(newbe_src);

    auto* mod = llvm::unwrap(compile->module);
    bool found_new_sender = false;

    for(auto& fn : *mod)
    {
      if(fn.isDeclaration())
        continue;

      llvm::StringRef fname = fn.getName();

      if(fname.contains("tag_create_") && fname.ends_with("__send") &&
        fname.starts_with("$"))
      {
        found_new_sender = true;
        EXPECT_TRUE(runtime_function_is_called_from("llvm.trap",
          fname.str().c_str())) << fname.str();
        EXPECT_FALSE(runtime_function_is_called_from("pony_sendv",
          fname.str().c_str())) << fname.str();
      }
    }

    EXPECT_TRUE(found_new_sender);
  }
}

TEST_F(NoAllocLTOTest, NoAllocIfdefExcludedLiteralFinaliserWithAllocatingEmbed)
{
  // A build with no \noalloc\ annotations must attach zero PONY_ATTR_NOALLOC
  // attributes, even when it has ifdef-excluded literals. TrapClass implements
  // only one member of the intersection in Calls.both, so it gets no method for
  // the call there.
  const char* src =
    "use @pony_os_errno[I32]()\n"
    "\n"
    "class FfiFinal\n"
    "  new create() => None\n"
    "  fun _final() => @pony_os_errno()\n"
    "\n"
    "trait PairT\n"
    "  fun @m(a: U8): U8\n"
    "\n"
    "interface PairI\n"
    "  fun @m(a: (U8, U8)): U8\n"
    "\n"
    "class HasPair is PairT\n"
    "  new create() => None\n"
    "  fun @m(a: (U8 | (U8, U8))): U8 => 0\n"
    "\n"
    "class TrapClass\n"
    "  new create() => None\n"
    "  fun @m(a: (U8, U8)): U8 => a._1\n"
    "\n"
    "primitive Calls\n"
    "  fun both(x: (PairT & PairI)): U8 => x.m(1)\n"
    "  fun on_i(x: PairI): U8 => x.m((1, 2))\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Calls.both(HasPair)\n"
    "    Calls.on_i(TrapClass)\n"
    "    let x =\n"
    "      ifdef \"noalloc_undefined_flag\" then\n"
    "        object\n"
    "          embed _e: FfiFinal = FfiFinal\n"
    "          be ping() => None\n"
    "          fun _final() => None\n"
    "        end\n"
    "      else\n"
    "        return\n"
    "      end\n"
    "    x.ping()";

  opt.release = true;
  TEST_COMPILE(src);
  EXPECT_FALSE(runtime_function_is_called_from("llvm.trap", "TrapClass$m_"));

  auto* mod = llvm::unwrap(compile->module);
  for(auto& fn : *mod)
  {
    EXPECT_FALSE(fn.hasFnAttribute(PONY_ATTR_NOALLOC))
      << "non-\\noalloc\\ build marked " << fn.getName().str();
  }

  EXPECT_FALSE(run_noalloc_check()) << errors_text();

  // A \noalloc\ method on an ifdef-excluded non-_final literal must omit
  // PONY_ATTR_NOALLOC so unselected ifdef branches do not activate LTO
  // \noalloc\ checking.
  {
    SCOPED_TRACE("ifdef-excluded noalloc method omits PONY_ATTR_NOALLOC");
    const char* excluded_noalloc_src =
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let x =\n"
      "      ifdef \"noalloc_undefined_flag\" then\n"
      "        object ref\n"
      "          fun \\noalloc\\ m(): String => String\n"
      "        end\n"
      "      else\n"
      "        return\n"
      "      end\n"
      "    x.m()";

    opt.release = true;
    TEST_COMPILE(excluded_noalloc_src);

    auto* emod = llvm::unwrap(compile->module);
    for(auto& fn : *emod)
    {
      EXPECT_FALSE(fn.hasFnAttribute(PONY_ATTR_NOALLOC))
        << "ifdef-excluded method marked " << fn.getName().str();
    }

    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // An ifdef-excluded actor literal's \noalloc\ _final still runs embedded
  // finalisers before its body, so it must still be checked for its embedded
  // FFI finaliser.
  {
    SCOPED_TRACE("ifdef-excluded noalloc _final with FFI embed fails");
    const char* excluded_final_src =
      "use @pony_os_errno[I32]()\n"
      "\n"
      "class FfiFinal\n"
      "  new create() => None\n"
      "  fun _final() => @pony_os_errno()\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let x =\n"
      "      ifdef \"noalloc_undefined_flag\" then\n"
      "        object\n"
      "          embed _e: FfiFinal = FfiFinal\n"
      "          be ping() => None\n"
      "          fun \\noalloc\\ _final() => None\n"
      "        end\n"
      "      else\n"
      "        return\n"
      "      end\n"
      "    x.ping()";

    opt.release = true;
    TEST_COMPILE(excluded_final_src);
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_report("an FFI call")) << errors_text();
  }
}

#ifndef PLATFORM_IS_ILP32
TEST_F(NoAllocLTOTest, NoAllocForwardingBeSlotOnNonActorClass)
{
  // A class implementing `fun \noalloc\ tag m(a: (U32 | None)): Any tag`
  // satisfies ITag and gets a non-trapping forwarding wrapper for `tag_m_Io`
  // on 64-bit targets (where U32 -> (U32 | None) uses a tagged pointer) when
  // (IBe & IBox) also participates. A \noalloc\ vtable call on ITag passes.
  std::string types =
    "interface IBe\n"
    "  be m(a: U32)\n"
    "\n"
    "interface IBox\n"
    "  fun box m(a: U32): Any tag\n"
    "\n"
    "interface ITag\n"
    "  fun tag m(a: U32): Any tag\n"
    "\n"
    "class OnlyTag\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ tag m(a: (U32 | None)): Any tag => this\n"
    "\n";
  std::string calls;

  for(const char* name : {"C1", "C2", "C3", "C4", "C5"})
  {
    types += std::string("class ") + name + "\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ tag m(a: U32): Any tag => this\n"
      "\n";
    calls += std::string("    P.f(") + name + ", 1)\n";
  }

  std::string src = types +
    "primitive P\n"
    "  fun \\noalloc\\ f(x: ITag tag, n: U32): Any tag => g(x, n)\n"
    "  fun g(x: ITag tag, n: U32): Any tag => x.m(n)\n"
    "  fun both(x: ((IBe & IBox) | None), n: U32): Any tag =>\n"
    "    match x\n"
    "    | let y: (IBe & IBox) => y.m(n)\n"
    "    end\n"
    "  fun box_call(x: IBox, n: U32): Any tag => x.m(n)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.both(None, 1)\n"
    "    P.box_call(OnlyTag, 1)\n"
    "    P.f(OnlyTag, 1)\n" + calls;

  opt.release = true;
  TEST_COMPILE(src.c_str());

  auto* mod = llvm::unwrap(compile->module);
  bool found_fwd = false;

  for(auto& fn : *mod)
  {
    if(fn.isDeclaration())
      continue;

    if(fn.getName().starts_with("OnlyTag$tag_m_Io"))
      found_fwd = true;
  }

  EXPECT_TRUE(found_fwd);
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}
#endif

TEST_F(NoAllocLTOTest, NoAllocBareCallOnGenericTraitIsectIgnoresOtherArg)
{
  // C1[U128] implements T[U128], not T[U8], so it cannot be a target of a
  // virtual call on (T[U8] & I) or (I & T[U8]) (ponylang/ponyc#8695).
  std::string types =
    "trait T[A: Any val]\n"
    "  fun @m(a: U128): String\n"
    "  fun \\noalloc\\ @m(a: U128): String iftype A <: U8\n"
    "\n"
    "interface I\n"
    "  fun @m(a: U128): String\n"
    "\n";
  std::string calls;

  // With this many types, the call goes through the vtable.
  for(const char* name : {"C1", "C2", "C3", "C4", "C5"})
  {
    types += std::string("class ") + name + "[A: Any val] is T[A]\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U128): String iftype A <: U8 => \"ok\"\n"
      "  fun @m(a: U128): String => String\n"
      "\n";
    calls += std::string("    f(") + name + "[U8], 1)\n";
  }

  for(const char* type : {"(T[U8] & I)", "(I & T[U8])"})
  {
    SCOPED_TRACE(type);
    std::string src = types +
      "actor Main\n"
      "  new create(env: Env) =>\n" + calls +
      "    i(C1[U128], 1)\n"
      "\n"
      "  fun \\noalloc\\ f(x: " + std::string(type) + ", n: U128): String =>\n"
      "    x.m(n)\n"
      "  fun i(x: I, n: U128): String => x.m(n)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Negative control: a call on I itself (via a non-\noalloc\ helper) still
  // has C1[U128] as a possible target and is rejected.
  {
    SCOPED_TRACE("interface negative control");
    std::string src = types +
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    f(C1[U8], 1)\n"
      "    i(C1[U128], 1)\n"
      "\n"
      "  fun \\noalloc\\ f(x: I, n: U128): String => i(x, n)\n"
      "  fun i(x: I, n: U128): String => x.m(n)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_are_behind_virtual_calls()) << errors_text();
  }

  // Bad[Box iso] provides T[Box tag] and not T[Box iso], so it isn't a
  // possible target of the call.
  {
    SCOPED_TRACE("iso type argument");
    std::string etypes =
      "class Box\n"
      "  new create() => None\n"
      "\n"
      "trait T[A]\n"
      "  fun @m(a: U128): String\n"
      "\n"
      "interface I\n"
      "  fun @m(a: U128): String\n"
      "\n"
      "class Bad[A: Box iso] is T[A!]\n"
      "  new create() => None\n"
      "  fun @m(a: U128): String => String\n"
      "\n";
    std::string ecalls;

    for(const char* name : {"G1", "G2", "G3", "G4", "G5"})
    {
      etypes += std::string("class ") + name + " is T[Box iso]\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: U128): String => \"ok\"\n"
        "\n";
      ecalls += std::string("    P.f(") + name + ", 1)\n";
    }

    std::string src = etypes +
      "primitive P\n"
      "  fun \\noalloc\\ f(x: (T[Box iso] & I), n: U128): String => g(x, n)\n"
      "  fun g(x: (T[Box iso] & I), n: U128): String => x.m(n)\n"
      "  fun on_i(x: I, n: U128): String => x.m(n)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + ecalls +
      "    P.on_i(Bad[Box iso], 1)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Bad[Box iso] is a possible target of these calls. A Box iso! is a Box tag.
  for(const char* provided : {"A", "A!"})
  {
    SCOPED_TRACE(std::string("target with iso type argument, T[") + provided +
      "]");
    std::string called = (std::string(provided) == "A") ?
      "T[Box iso]" : "T[Box tag]";
    std::string src =
      "class Box\n"
      "  new create() => None\n"
      "trait T[A]\n"
      "  fun @m(a: U128): String\n"
      "class Bad[A: Box iso] is T[" + std::string(provided) + "]\n"
      "  new create() => None\n"
      "  fun @m(a: U128): String => String\n"
      "class Good is " + called + "\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U128): String => \"ok\"\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + called + ", n: U128): String => g(x, n)\n"
      "  fun g(x: " + called + ", n: U128): String => x.m(n)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(Good, 1)\n"
      "    P.g(Bad[Box iso], 1)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_are_behind_virtual_calls()) << errors_text();
  }

  // Generic concrete class in a union: C[U128] cannot be a target of a call on
  // (C[U8] | D1 | D2 | D3 | D4).
  {
    SCOPED_TRACE("generic concrete class in union");
    std::string ctypes =
      "class C[A: Any val]\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U128): String iftype A <: U8 => \"ok\"\n"
      "  fun @m(a: U128): String => String\n"
      "\n";
    std::string ccalls;

    for(const char* name : {"D1", "D2", "D3", "D4"})
    {
      ctypes += std::string("class ") + name + "\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: U128): String => \"ok\"\n"
        "\n";
      ccalls += std::string("    P.f(") + name + ", 1)\n";
    }

    std::string src = ctypes +
      "primitive P\n"
      "  fun \\noalloc\\ f(x: (C[U8] | D1 | D2 | D3 | D4), n: U128): String =>\n"
      "    g(x, n)\n"
      "  fun g(x: (C[U8] | D1 | D2 | D3 | D4), n: U128): String => x.m(n)\n"
      "  fun other(x: C[U128], n: U128): String => x.m(n)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + ccalls +
      "    P.f(C[U8], 1)\n"
      "    P.other(C[U128], 1)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_P(NoAllocTargetTest, TakesTupleOutOfObjectBehindVirtualCall)
{
  // The method that the call runs takes a tuple out of an object. If a tuple in
  // the program has a U128 where the result has an Any val, that can need a
  // box.
  for(bool box : {false, true})
  {
    SCOPED_TRACE(box);
    TearDown();
    SetUp();
    std::string types =
      "trait T\n"
      "  fun \\noalloc\\ m(b: U32): (U32, Any val)\n"
      "interface I\n"
      "  fun m(b: (U32 | None)): (U32, Any val)\n";
    std::string calls;

    for(const char* name : {"C1", "C2", "C3", "C4", "C5"})
    {
      types += std::string("class ") + name + " is T\n"
        "  let _x: ((U32, String) | (U32, Env))\n"
        "  new create() => _x = (7, \"seven\")\n"
        "  fun \\noalloc\\ m(b: (U32 | None)): "
          "((U32, String) | (U32, Env)) => _x\n";
      calls += std::string("    P.f(") + name + ")\n";
    }

    std::string src = types +
      "primitive P\n"
      "  fun \\noalloc\\ f(x: (T & I)): U32 => x.m(1)._1\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + calls;

    if(box)
    {
      // This class has the same method, with a tuple that needs the box.
      src +=
        "    P.f(D)\n"
        "class D is T\n"
        "  let _x: ((U32, String) | (U32, U128))\n"
        "  new create() => _x = (7, U128(8))\n"
        "  fun \\noalloc\\ m(b: (U32 | None)): "
          "((U32, String) | (U32, U128)) => _x\n";
    }

    opt.release = true;
    TEST_COMPILE(src.c_str());

    if(!box)
    {
      // On a 32-bit target, f makes a box for the argument.
      check_small_number_in_object();
      continue;
    }

    EXPECT_TRUE(run_noalloc_check());

    if(!target_is_ilp32(opt.triple))
      EXPECT_TRUE(all_errors_are_behind_virtual_calls()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocMembersGuaranteeEdgeCases)
{
  // (T1 & I & T2) where T1 is \noalloc\ with a different typearg count, I is
  // not \noalloc\, and T2 is \noalloc\ with matching typearg count. Both
  // orders must skip T1 cleanly without crashing.
  for(const char* type : {"(T1 & I & T2)", "(T2 & I & T1)"})
  {
    SCOPED_TRACE(std::string("typearg-count 0-vs-1 ") + type);
    std::string types =
      "trait T1\n"
      "  fun \\noalloc\\ @m[Z: Any val](a: Z): U32\n"
      "\n"
      "interface I\n"
      "  fun @m(a: U128): U32\n"
      "\n"
      "trait T2\n"
      "  fun \\noalloc\\ @m(a: U128): U32\n"
      "\n";

    std::string src = types +
      "primitive P\n"
      "  fun \\noalloc\\ run(x: (" + std::string(type) + " | None)): U32 =>\n"
      "    match x\n"
      "    | let y: " + std::string(type) + " => g[" + std::string(type) +
        "](y)\n"
      "    else\n"
      "      0\n"
      "    end\n"
      "  fun g[X: I ref](y: X): U32 => y.m(1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.run(None)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Generic \noalloc\ bare method on (T & I) and (I & T) whose type argument
  // meets T's constraint, with U128 -> (U128 | None) so forwarding boxes U128.
  for(const char* type : {"(T & I)", "(I & T)"})
  {
    SCOPED_TRACE(std::string("generic-typearg happy-path ") + type);
    std::string types =
      "trait V1\n"
      "primitive K1 is V1\n"
      "\n"
      "trait T\n"
      "  fun \\noalloc\\ @m[Z: V1 val](a: U128): U32\n"
      "\n"
      "interface I\n"
      "  fun @m[Z: V1 val](a: U128): U32\n"
      "\n";
    std::string calls;

    for(const char* name : {"C1", "C2", "C3", "C4", "C5"})
    {
      types += std::string("class ") + name + " is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m[Z: V1 val](a: (U128 | None)): U32 =>\n"
        "    match a | let n: U128 => 1 else 0 end\n"
        "\n";
      calls += std::string("    P.f(") + name + ", 1)\n";
    }

    std::string src = types +
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + std::string(type) + ", n: U128): U32 =>\n"
      "    g(x, n)\n"
      "  fun g(x: " + std::string(type) + ", n: U128): U32 => x.m[K1](n)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + calls;

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Generic call on (T1 & I & T2) where \noalloc\ T1 takes no type parameters
  // and \noalloc\ T2 takes one.
  for(const char* type : {"(T1 & I & T2)", "(T2 & I & T1)"})
  {
    SCOPED_TRACE(std::string("typearg-count 1-vs-0 ") + type);
    std::string src =
      "trait T1\n"
      "  fun \\noalloc\\ @m(a: U128): U32\n"
      "\n"
      "interface I\n"
      "  fun @m[Z: Any val](a: U128): U32\n"
      "\n"
      "trait T2\n"
      "  fun \\noalloc\\ @m[Z: Any val](a: U128): U32\n"
      "\n"
      "primitive P\n"
      "  fun \\noalloc\\ run(x: (" + std::string(type) + " | None)): U32 =>\n"
      "    match x\n"
      "    | let y: " + std::string(type) + " => g[" + std::string(type) +
        "](y)\n"
      "    else\n"
      "      0\n"
      "    end\n"
      "  fun g[X: I ref](y: X): U32 => y.m[U8](1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.run(None)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Parameter-count mismatch (1-param \noalloc\ member vs 2-param call): T1
  // must be skipped cleanly without crashing when checking the 2-param call.
  for(const char* type : {"(T1 & I & T2)", "(T2 & I & T1)"})
  {
    SCOPED_TRACE(std::string("param-count 1-vs-2 ") + type);
    std::string src =
      "trait T1\n"
      "  fun \\noalloc\\ @m(a: U128): U32\n"
      "\n"
      "interface I\n"
      "  fun @m(a: U128, b: U32): U32\n"
      "\n"
      "trait T2\n"
      "  fun \\noalloc\\ @m(a: U128, b: U32): U32\n"
      "\n"
      "primitive P\n"
      "  fun \\noalloc\\ run(x: (" + std::string(type) + " | None)): U32 =>\n"
      "    match x\n"
      "    | let y: " + std::string(type) + " => g[" + std::string(type) +
        "](y)\n"
      "    else\n"
      "      0\n"
      "    end\n"
      "  fun g[X: I ref](y: X): U32 => y.m(1, 2)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.run(None)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Parameter-count mismatch (2-param \noalloc\ member vs 1-param call): T1's
  // 2-param \noalloc\ method must not mark a 1-param call on ((T1 & I) | Good)
  // \noalloc\ even though T1's first parameter and result match I's signature.
  // BadGood returns its boxed U128 parameter so marking the union call
  // \noalloc\ triggers a link-time allocation error.
  for(const char* type : {"((T1 & I) | Good)", "((I & T1) | Good)"})
  {
    SCOPED_TRACE(std::string("param-count 2-vs-1 ") + type);
    std::string src =
      "trait T1\n"
      "  fun \\noalloc\\ @m(a: U128, b: U32): (U128 | String)\n"
      "\n"
      "interface I\n"
      "  fun @m(a: U128): (U128 | String)\n"
      "\n"
      "trait Good\n"
      "  fun \\noalloc\\ @m(a: U128): (U128 | String)\n"
      "\n"
      "class BadGood is Good\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | String)): (U128 | String) => a\n"
      "\n"
      "primitive P\n"
      "  fun run(x: " + std::string(type) + "): (U128 | String) =>\n"
      "    g[" + std::string(type) + "](x)\n"
      "  fun g[X: (I ref | Good ref)](x: X): (U128 | String) => x.m(1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.run(BadGood)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Nested intersection through type aliases: (I2 & TI) where TI is (I & T).
  {
    SCOPED_TRACE("nested typealias isect");
    std::string types =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128): U32\n"
      "\n"
      "interface I\n"
      "  fun @m(a: U128): U32\n"
      "\n"
      "interface I2\n"
      "  fun @m(a: U128): U32\n"
      "\n"
      "type TI is (I & T)\n"
      "type TI2 is (I2 & TI)\n"
      "\n";
    std::string calls;

    for(const char* name : {"C1", "C2", "C3", "C4", "C5"})
    {
      types += std::string("class ") + name + " is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None)): U32 =>\n"
        "    match a | let n: U128 => 1 else 0 end\n"
        "\n";
      calls += std::string("    P.f(") + name + ", 1)\n";
    }

    std::string src = types +
      "primitive P\n"
      "  fun \\noalloc\\ f(x: TI2, n: U128): U32 => g(x, n)\n"
      "  fun g(x: TI2, n: U128): U32 => x.m(n)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + calls;

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Bare/non-bare conflict with `this->` in an `iftype` guard inside a union
  // with a bare trait must compile cleanly.
  {
    SCOPED_TRACE("conflict with this-> iftype guard");
    const char* src =
      "class Foo\n"
      "class Cell[T]\n"
      "\n"
      "trait A[X]\n"
      "  fun box f(): U32 iftype X <: Cell[this->Foo ref] ref => 1\n"
      "  fun box f(): U32 => 2\n"
      "\n"
      "trait B\n"
      "  fun \\noalloc\\ @f(): U32\n"
      "\n"
      "trait C\n"
      "  fun \\noalloc\\ @f(): U32\n"
      "\n"
      "interface HasF\n"
      "  fun @f(): U32\n"
      "\n"
      "type Mixed is ((A[Cell[Foo box] ref] box & B box) | C box)\n"
      "\n"
      "primitive P\n"
      "  fun run(x: (Mixed | None)): U32 =>\n"
      "    match x\n"
      "    | let y: Mixed => g[Mixed](y)\n"
      "    else\n"
      "      0\n"
      "    end\n"
      "\n"
      "  fun g[X: HasF box](x: X): U32 => x.f()\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.run(None)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Non-\noalloc\ call on (A & B) and (B & A) where A's \noalloc\ method
  // rejects the type argument and C's implementation either boxes the result
  // or runs a non-\noalloc\ default must pass.
  for(const char* type : {"(A & B)", "(B & A)"})
  {
    SCOPED_TRACE(std::string("constraint-reject boxing ") + type);
    std::string src =
      "trait val V1\n"
      "\n"
      "trait A\n"
      "  fun \\noalloc\\ @m[Z: V1](a: Z): (Z | None)\n"
      "\n"
      "trait B\n"
      "  fun @m[Z: Any val](a: Z): (Z | None)\n"
      "\n"
      "class C is (A & B)\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m[Z: Any val](a: Z): Z => a\n"
      "\n"
      "primitive P\n"
      "  fun run(x: " + std::string(type) + ", a: U128): (U128 | None) =>\n"
      "    g[" + std::string(type) + "](x, a)\n"
      "  fun g[X: B ref](x: X, a: U128): (U128 | None) => x.m[U128](a)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.run(C, 3)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* type : {"(A & B)", "(B & A)"})
  {
    SCOPED_TRACE(std::string("constraint-reject non-noalloc default ") + type);
    std::string src =
      "trait val V1\n"
      "\n"
      "trait A\n"
      "  fun \\noalloc\\ @m[Z: V1](a: Z): String\n"
      "\n"
      "trait B\n"
      "  fun @m[Z: Any val](a: Z): String\n"
      "\n"
      "class C is (A & B)\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m[Z: Any val](a: (Z | None)): String\n"
      "    iftype Z <: V1 => \"ok\"\n"
      "  fun @m[Z: Any val](a: (Z | None)): String => String\n"
      "\n"
      "primitive P\n"
      "  fun run(x: " + std::string(type) + ", a: U128): String =>\n"
      "    g[" + std::string(type) + "](x, a)\n"
      "  fun g[X: B ref](x: X, a: U128): String => x.m[U128](a)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.run(C, 3)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocVirtualCallSkipsIncompatibleBareTargets)
{
  // Concrete classes whose parameter or result types are incompatible with an
  // interface's bare method are excluded from virtual-call analysis. They
  // implement only one member of the intersection in `both`, so they also get no
  // method for the call there.
  {
    SCOPED_TRACE("bare void vs U128");
    const char* src =
      "use @pony_os_errno[I32]()\n"
      "\n"
      "trait Quiet\n"
      "  fun \\noalloc\\ @m(a: U32): None\n"
      "\n"
      "interface NothingOrNumber\n"
      "  fun @m(a: U32): (U128 | None)\n"
      "\n"
      "interface Nothing\n"
      "  fun @m(a: U32): None\n"
      "\n"
      "class Quiet1 is Quiet\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U32): None =>\n"
      "    while true do a end\n"
      "\n"
      "class Quiet2 is Quiet\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U32): None =>\n"
      "    while true do a end\n"
      "\n"
      "class Counter\n"
      "  new create() => None\n"
      "  fun @m(a: U32): U128 =>\n"
      "    @pony_os_errno()\n"
      "    1\n"
      "\n"
      "primitive Calls\n"
      "  fun \\noalloc\\ quiet(x: Quiet, n: U32): U32 => nothing(x, n)\n"
      "  fun nothing(x: Nothing, n: U32): U32 => x.m(n); n\n"
      "  fun quiet_both(x: (Quiet & NothingOrNumber), n: U32): U32 =>\n"
      "    x.m(n); n\n"
      "  fun nothing_or_number(x: NothingOrNumber, n: U32): (U128 | None) =>\n"
      "    x.m(n)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Calls.quiet(Quiet1, 7)\n"
      "    Calls.quiet(Quiet2, 7)\n"
      "    Calls.quiet_both(Quiet2, 7)\n"
      "    Calls.nothing_or_number(Counter, 7)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("bare U32 vs U128");
    const char* src =
      "use @pony_os_errno[I32]()\n"
      "\n"
      "trait Small\n"
      "  fun \\noalloc\\ @m(a: U32): U32\n"
      "\n"
      "interface SmallOrBig\n"
      "  fun @m(a: U32): (U128 | U32)\n"
      "\n"
      "interface OnlySmall\n"
      "  fun @m(a: U32): U32\n"
      "\n"
      "class Small1 is Small\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U32): U32 => a\n"
      "\n"
      "class Small2 is Small\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U32): U32 => a\n"
      "\n"
      "class Big\n"
      "  new create() => None\n"
      "  fun @m(a: U32): U128 =>\n"
      "    @pony_os_errno()\n"
      "    1\n"
      "\n"
      "primitive Calls\n"
      "  fun \\noalloc\\ small(x: Small, n: U32): U32 => only_small(x, n)\n"
      "  fun only_small(x: OnlySmall, n: U32): U32 => x.m(n)\n"
      "  fun both(x: (Small & SmallOrBig), n: U32): U32 => x.m(n)\n"
      "  fun small_or_big(x: SmallOrBig, n: U32): (U128 | U32) => x.m(n)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Calls.small(Small1, 7)\n"
      "    Calls.small(Small2, 7)\n"
      "    Calls.both(Small2, 7)\n"
      "    Calls.small_or_big(Big, 7)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(runtime_function_is_called_from("llvm.trap", "Big$m_"));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("bare U32 vs String result");
    const char* src =
      "use @pony_os_errno[I32]()\n"
      "\n"
      "trait Small\n"
      "  fun \\noalloc\\ @m(a: U32): U32\n"
      "\n"
      "interface SmallOrText\n"
      "  fun @m(a: U32): (String | U32)\n"
      "\n"
      "interface OnlySmall\n"
      "  fun @m(a: U32): U32\n"
      "\n"
      "class Small1 is Small\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U32): U32 => a\n"
      "\n"
      "class Small2 is Small\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U32): U32 => a\n"
      "\n"
      "class Text\n"
      "  new create() => None\n"
      "  fun @m(a: U32): String =>\n"
      "    @pony_os_errno()\n"
      "    \"ok\"\n"
      "\n"
      "primitive Calls\n"
      "  fun \\noalloc\\ small(x: Small, n: U32): U32 => only_small(x, n)\n"
      "  fun only_small(x: OnlySmall, n: U32): U32 => x.m(n)\n"
      "  fun both(x: (Small & SmallOrText), n: U32): U32 => x.m(n)\n"
      "  fun small_or_text(x: SmallOrText, n: U32): (String | U32) => x.m(n)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Calls.small(Small1, 7)\n"
      "    Calls.small(Small2, 7)\n"
      "    Calls.both(Small2, 7)\n"
      "    Calls.small_or_text(Text, 7)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("bare tuple (U32, U32) vs (U32, I32)");
    const char* src =
      "use @pony_os_errno[I32]()\n"
      "\n"
      "trait PairUU\n"
      "  fun \\noalloc\\ @m(a: U32): (U32, U32)\n"
      "\n"
      "interface AnyPair\n"
      "  fun @m(a: U32): ((U32, U32) | (U32, I32))\n"
      "\n"
      "interface OnlyUU\n"
      "  fun @m(a: U32): (U32, U32)\n"
      "\n"
      "class UU1 is PairUU\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U32): (U32, U32) => (a, a)\n"
      "\n"
      "class UU2 is PairUU\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U32): (U32, U32) => (a, a)\n"
      "\n"
      "class UI\n"
      "  new create() => None\n"
      "  fun @m(a: U32): (U32, I32) =>\n"
      "    @pony_os_errno()\n"
      "    (a, 1)\n"
      "\n"
      "primitive Calls\n"
      "  fun \\noalloc\\ uu(x: PairUU, n: U32): (U32, U32) => only_uu(x, n)\n"
      "  fun only_uu(x: OnlyUU, n: U32): (U32, U32) => x.m(n)\n"
      "  fun both(x: (PairUU & AnyPair), n: U32): (U32, U32) => x.m(n)\n"
      "  fun any_pair(x: AnyPair, n: U32): ((U32, U32) | (U32, I32)) =>\n"
      "    x.m(n)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Calls.uu(UU1, 7)\n"
      "    Calls.uu(UU2, 7)\n"
      "    Calls.both(UU2, 7)\n"
      "    Calls.any_pair(UI, 7)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(runtime_function_is_called_from("llvm.trap", "UI$m_"));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("tuple result (U32, U32) vs (U32, String)");
    const char* src =
      "use @pony_os_errno[I32]()\n"
      "\n"
      "trait PairUU\n"
      "  fun \\noalloc\\ @m(a: U32): (U32, U32)\n"
      "\n"
      "interface AnyPair\n"
      "  fun @m(a: U32): ((U32, U32) | (U32, String))\n"
      "\n"
      "interface OnlyUU\n"
      "  fun @m(a: U32): (U32, U32)\n"
      "\n"
      "class UU1 is PairUU\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U32): (U32, U32) => (a, a)\n"
      "\n"
      "class UU2 is PairUU\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U32): (U32, U32) => (a, a)\n"
      "\n"
      "class US\n"
      "  new create() => None\n"
      "  fun @m(a: U32): (U32, String) =>\n"
      "    @pony_os_errno()\n"
      "    (a, \"hi\")\n"
      "\n"
      "primitive Calls\n"
      "  fun \\noalloc\\ uu(x: PairUU, n: U32): (U32, U32) => only_uu(x, n)\n"
      "  fun only_uu(x: OnlyUU, n: U32): (U32, U32) => x.m(n)\n"
      "  fun both(x: (PairUU & AnyPair), n: U32): (U32, U32) => x.m(n)\n"
      "  fun any_pair(x: AnyPair, n: U32): ((U32, U32) | (U32, String)) =>\n"
      "    x.m(n)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Calls.uu(UU1, 7)\n"
      "    Calls.uu(UU2, 7)\n"
      "    Calls.both(UU2, 7)\n"
      "    Calls.any_pair(US, 7)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("tuple result (U32, U32) vs non-tuple String");
    const char* src =
      "use @pony_os_errno[I32]()\n"
      "\n"
      "trait PairUU\n"
      "  fun \\noalloc\\ @m(a: U32): (U32, U32)\n"
      "\n"
      "interface PairOrText\n"
      "  fun @m(a: U32): ((U32, U32) | String)\n"
      "\n"
      "interface OnlyUU\n"
      "  fun @m(a: U32): (U32, U32)\n"
      "\n"
      "class UU1 is PairUU\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U32): (U32, U32) => (a, a)\n"
      "\n"
      "class UU2 is PairUU\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U32): (U32, U32) => (a, a)\n"
      "\n"
      "class Text\n"
      "  new create() => None\n"
      "  fun @m(a: U32): String =>\n"
      "    @pony_os_errno()\n"
      "    \"hi\"\n"
      "\n"
      "primitive Calls\n"
      "  fun \\noalloc\\ uu(x: PairUU, n: U32): (U32, U32) => only_uu(x, n)\n"
      "  fun only_uu(x: OnlyUU, n: U32): (U32, U32) => x.m(n)\n"
      "  fun both(x: (PairUU & PairOrText), n: U32): (U32, U32) => x.m(n)\n"
      "  fun pair_or_text(x: PairOrText, n: U32): ((U32, U32) | String) =>\n"
      "    x.m(n)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Calls.uu(UU1, 7)\n"
      "    Calls.uu(UU2, 7)\n"
      "    Calls.both(UU2, 7)\n"
      "    Calls.pair_or_text(Text, 7)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("tuple result (U32, U32) vs boxed union");
    const char* src =
      "use @pony_os_errno[I32]()\n"
      "\n"
      "trait PairUU\n"
      "  fun \\noalloc\\ @m(a: U32): (U32, U32)\n"
      "\n"
      "interface AnyPair\n"
      "  fun @m(a: U32): ((U32, U32) | (U32, I32))\n"
      "\n"
      "interface OnlyUU\n"
      "  fun @m(a: U32): (U32, U32)\n"
      "\n"
      "class UU1 is PairUU\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U32): (U32, U32) => (a, a)\n"
      "\n"
      "class UU2 is PairUU\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U32): (U32, U32) => (a, a)\n"
      "\n"
      "class Mixed\n"
      "  new create() => None\n"
      "  fun @m(a: U32): ((U32, U32) | (U32, I32)) =>\n"
      "    @pony_os_errno()\n"
      "    (a, I32(1))\n"
      "\n"
      "primitive Calls\n"
      "  fun \\noalloc\\ uu(x: PairUU, n: U32): (U32, U32) => only_uu(x, n)\n"
      "  fun only_uu(x: OnlyUU, n: U32): (U32, U32) => x.m(n)\n"
      "  fun both(x: (PairUU & AnyPair), n: U32): (U32, U32) => x.m(n)\n"
      "  fun any_pair(x: AnyPair, n: U32): ((U32, U32) | (U32, I32)) =>\n"
      "    x.m(n)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Calls.uu(UU1, 7)\n"
      "    Calls.uu(UU2, 7)\n"
      "    Calls.both(UU2, 7)\n"
      "    Calls.any_pair(Mixed, 7)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("bare param U32 vs String");
    const char* src =
      "use @pony_os_errno[I32]()\n"
      "\n"
      "trait NumArg\n"
      "  fun \\noalloc\\ @m(a: U32): U32\n"
      "\n"
      "interface TextArg\n"
      "  fun @m(a: String): U32\n"
      "\n"
      "interface OnlyNum\n"
      "  fun @m(a: U32): U32\n"
      "\n"
      "class Both1 is NumArg\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U32 | String)): U32 => 1\n"
      "\n"
      "class Both2 is NumArg\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U32 | String)): U32 => 2\n"
      "\n"
      "class OnlyText\n"
      "  new create() => None\n"
      "  fun @m(a: String): U32 =>\n"
      "    @pony_os_errno()\n"
      "    0\n"
      "\n"
      "primitive Calls\n"
      "  fun \\noalloc\\ num(x: NumArg, n: U32): U32 => only_num(x, n)\n"
      "  fun only_num(x: OnlyNum, n: U32): U32 => x.m(n)\n"
      "  fun both(x: (NumArg & TextArg), n: U32): U32 => x.m(n)\n"
      "  fun text(x: TextArg, s: String): U32 => x.m(s)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Calls.num(Both1, 7)\n"
      "    Calls.num(Both2, 7)\n"
      "    Calls.both(Both2, 7)\n"
      "    Calls.text(OnlyText, \"hi\")";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("bare tuple param (U32, U32) vs (U32, String) and String");
    const char* src =
      "use @pony_os_errno[I32]()\n"
      "\n"
      "trait PairNumArg\n"
      "  fun \\noalloc\\ @m(a: (U32, U32)): U32\n"
      "\n"
      "interface PairTextArg\n"
      "  fun @m(a: (U32, String)): U32\n"
      "\n"
      "interface TextArg\n"
      "  fun @m(a: String): U32\n"
      "\n"
      "interface OnlyPairNum\n"
      "  fun @m(a: (U32, U32)): U32\n"
      "\n"
      "class Both1 is PairNumArg\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: Any val): U32 => 1\n"
      "\n"
      "class Both2 is PairNumArg\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: Any val): U32 => 2\n"
      "\n"
      "class OnlyPairText\n"
      "  new create() => None\n"
      "  fun @m(a: (U32, String)): U32 =>\n"
      "    @pony_os_errno()\n"
      "    0\n"
      "\n"
      "class OnlyText\n"
      "  new create() => None\n"
      "  fun @m(a: String): U32 =>\n"
      "    @pony_os_errno()\n"
      "    0\n"
      "\n"
      "primitive Calls\n"
      "  fun \\noalloc\\ pnum(x: PairNumArg, a: (U32, U32)): U32 =>\n"
      "    only_pnum(x, a)\n"
      "  fun only_pnum(x: OnlyPairNum, a: (U32, U32)): U32 => x.m(a)\n"
      "  fun both1(x: (PairNumArg & PairTextArg), a: (U32, U32)): U32 =>\n"
      "    x.m(a)\n"
      "  fun both2(x: (PairNumArg & TextArg), a: (U32, U32)): U32 => x.m(a)\n"
      "  fun ptext(x: PairTextArg, a: (U32, String)): U32 => x.m(a)\n"
      "  fun text(x: TextArg, s: String): U32 => x.m(s)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Calls.pnum(Both1, (7, 8))\n"
      "    Calls.pnum(Both2, (7, 8))\n"
      "    Calls.both1(Both2, (7, 8))\n"
      "    Calls.both2(Both2, (7, 8))\n"
      "    Calls.ptext(OnlyPairText, (7, \"hi\"))\n"
      "    Calls.text(OnlyText, \"hi\")";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Positive control: a concrete class returning a boxed union
  // ((U32, String) | (U32, None)) satisfies OnlyUOpt returning
  // (U32, (String | None)) (result mangle 2TIo), so it must NOT be skipped or
  // trapped and must fail a \noalloc\ call on OnlyUOpt.
  {
    SCOPED_TRACE("positive control boxed union satisfying tuple interface");
    const char* src =
      "use @pony_os_errno[I32]()\n"
      "\n"
      "trait PairUString\n"
      "  fun \\noalloc\\ @m(a: U32): (U32, String)\n"
      "\n"
      "interface OnlyUOpt\n"
      "  fun @m(a: U32): (U32, (String | None))\n"
      "\n"
      "class Good1 is PairUString\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U32): (U32, String) => (a, \"ok\")\n"
      "\n"
      "class Bad\n"
      "  new create() => None\n"
      "  fun @m(a: U32): ((U32, String) | (U32, None)) =>\n"
      "    @pony_os_errno()\n"
      "    (a, \"bad\")\n"
      "\n"
      "primitive Calls\n"
      "  fun \\noalloc\\ f(x: OnlyUOpt, n: U32): (U32, (String | None)) =>\n"
      "    g(x, n)\n"
      "  fun g(x: OnlyUOpt, n: U32): (U32, (String | None)) => x.m(n)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Calls.f(Good1, 7)\n"
      "    Calls.f(Bad, 7)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_are_behind_virtual_calls()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocReachableForwardingDoesNotTrap)
{
  // Reachable forwarding wrappers must not emit llvm.trap() when a call
  // produces a tuple-of-unions parameter (U32, (String | Bytes)) and a
  // concrete subtype accepts the union-of-tuples
  // ((U32, String) | (U32, Bytes)).
  const char* src =
    "type Bytes is Array[U8] val\n"
    "\n"
    "trait ResultT\n"
    "  fun @m(a: (U32, String)): U64\n"
    "\n"
    "interface ResultI\n"
    "  fun @m(a: (U32, Bytes)): (U64 | None)\n"
    "\n"
    "class Result1 is ResultT\n"
    "  new create() => None\n"
    "  fun @m(a: ((U32, String) | (U32, Bytes))): U64 => 42\n"
    "\n"
    "class Result2 is ResultT\n"
    "  new create() => None\n"
    "  fun @m(a: (U32, (String | Bytes))): U64 => 43\n"
    "\n"
    "primitive Calls\n"
    "  fun generic[X: ResultI ref](x: X, y: Bytes): U64 =>\n"
    "    match x.m((1, y)) | let n: U64 => n else 0 end\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: Bytes = recover val Array[U8] end\n"
    "    let r1: (ResultT & ResultI) = Result1\n"
    "    let r2: (ResultT & ResultI) = Result2\n"
    "    Calls.generic[(ResultT & ResultI)](r1, y)\n"
    "    Calls.generic[(ResultT & ResultI)](r2, y)";

  opt.release = true;
  TEST_COMPILE(src);

  auto* mod = llvm::unwrap(compile->module);
  bool found_result1_fwd = false;

  for(auto& fn : *mod)
  {
    if(!fn.isDeclaration() && fn.getName().starts_with("Result1$m_2TIo"))
      found_result1_fwd = true;
  }

  EXPECT_TRUE(found_result1_fwd);
  EXPECT_FALSE(runtime_function_is_called_from("llvm.trap", "Result1$m_"));
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}

#ifndef PLATFORM_IS_ILP32
TEST_F(NoAllocLTOTest, NoAllocConvertsLikeRequiresBaseNoAlloc)
{
  // A call on a non-\noalloc\ intersection (I & J) must not inherit
  // \noalloc\ from an unrelated trait Key that shares I's signature on C.
  const char* src =
    "interface Named\n"
    "  fun name(): String\n"
    "\n"
    "class val Bob\n"
    "  new val create() => None\n"
    "  fun name(): String => \"bob\"\n"
    "\n"
    "trait Key\n"
    "  fun \\noalloc\\ @m(a: U128, b: U32): U32\n"
    "\n"
    "interface I\n"
    "  fun @m(a: U128, b: U32): U32\n"
    "\n"
    "interface J\n"
    "  fun @m(a: U128, b: Named val): U32\n"
    "\n"
    "class C is Key\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ @m(a: (U128 | None), b: (Named val | U32)): U32 =>\n"
    "    match a | let n: U128 => 1 else 0 end\n"
    "\n"
    "primitive P\n"
    "  fun call_ij(x: (I & J), b: Named val): U32 =>\n"
    "    generic[(I & J)](x, b)\n"
    "  fun generic[X: J ref](x: X, b: Named val): U32 =>\n"
    "    x.m(U128(1), b)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let k: Key = C\n"
    "    k.m(U128(1), 5)\n"
    "    P.call_ij(C, Bob)";

  opt.release = true;
  TEST_COMPILE(src);

  auto* mod = llvm::unwrap(compile->module);
  bool found_ij_wrapper = false;

  for(auto& fn : *mod)
  {
    if(fn.isDeclaration())
      continue;

    llvm::StringRef fname = fn.getName();

    if(fname.starts_with("C$m_QoI"))
    {
      found_ij_wrapper = true;
      EXPECT_FALSE(fn.hasFnAttribute(PONY_ATTR_NOALLOC))
        << fname.str();
    }
  }

  EXPECT_TRUE(found_ij_wrapper);
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}
#endif

TEST_F(NoAllocLTOTest, NoAllocCallSpecificBareIntersectionMethod)
{
  // Call-specific bare intersection method where T1 is not \noalloc\ (returns
  // (U128 | String)) and T2 is \noalloc\ (returns U128), with C1..C5 taking
  // (U128 | None) so forwarding boxes U128 and \noalloc\ must come from the
  // call-specific intersection method in both orders.
  for(const char* type : {"(T1 & T2)", "(T2 & T1)"})
  {
    SCOPED_TRACE(std::string("call-specific ") + type);
    std::string types =
      "trait T1\n"
      "  fun @m(a: U128): (U128 | String)\n"
      "\n"
      "trait T2\n"
      "  fun \\noalloc\\ @m(a: U128): U128\n"
      "\n";
    std::string calls;

    for(const char* name : {"C1", "C2", "C3", "C4", "C5"})
    {
      types += std::string("class ") + name + " is (T1 & T2)\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None)): U128 =>\n"
        "    match a | let n: U128 => n else 0 end\n"
        "\n";
      calls += std::string("    P.f(") + name + ")\n";
    }

    std::string src = types +
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + std::string(type) + "): U128 =>\n"
      "    g[" + std::string(type) + "](x)\n"
      "  fun g[X: T2 ref](x: X): U128 => x.m(1)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + calls;

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocVirtualCallSkipsNeedsFFITarget)
{
  // A method can only run via FFI (PONY_ATTR_NEEDS_FFI) if its receiver is a
  // ref primitive or a val actor. Virtual calls through a vtable (>= 5 concrete
  // subtypes) must skip it just like direct calls do. That includes a fun tag,
  // whose function for the other capabilities can run without the FFI.
  struct { const char* def; const char* receiver; } types[] =
  {
    {"primitive NeedsFFI\n", "ref"},
    {"actor NeedsFFI\n  new create() => None\n", "val"}
  };

  opt.release = true;

  for(const auto& type : types)
  {
    std::string receiver = type.receiver;

    for(const std::string& cap : {receiver, std::string("tag")})
    {
      for(const char* matched : {"p.m()", "0"})
      {
        SCOPED_TRACE(receiver + " " + cap + " " + matched);
        std::string src =
          "use @pony_os_errno[I32]()\n"
          "\n"
          "interface I\n"
          "  fun " + cap + " m(): I32\n"
          "\n" + type.def +
          "  fun " + cap + " m(): I32 => @pony_os_errno()\n"
          "\n";
        std::string calls;

        for(const char* name : {"C1", "C2", "C3", "C4", "C5"})
        {
          src += std::string("class ") + name + "\n"
            "  new create() => None\n"
            "  fun \\noalloc\\ " + cap + " m(): I32 => 1\n"
            "\n";
          calls += std::string("    P.f(recover ") + name + " end)\n";
        }

        src +=
          "primitive P\n"
          "  fun \\noalloc\\ f(x: I " + receiver + "): I32 => g(x)\n"
          "  fun g(x: I " + receiver + "): I32 => x.m()\n"
          "  fun reach(x: I " + receiver + "): I32 =>\n"
          "    match x\n"
          "    | let p: NeedsFFI " + receiver + " => " + matched + "\n"
          "    else\n"
          "      0\n"
          "    end\n"
          "\n"
          "actor Main\n"
          "  new create(env: Env) =>\n" + calls +
          "    P.reach(recover C1 end)";

        TEST_COMPILE(src.c_str());
        EXPECT_FALSE(run_noalloc_check()) << errors_text();
      }
    }
  }
}

TEST_F(NoAllocLTOTest, NoAllocUnionRespectsMemberCapAndEntryCap)
{
  // A union call on `(A trn | B trn)` where B defines `fun box m[X]` must
  // evaluate B's `this->` iftype guard with `ref` (the compiled method's entry
  // capability), not B's declared `box` capability. Otherwise B's `\noalloc\`
  // specialization matches `Cell[String box] ref` under `box` while B's
  // compiled `ref` method selects the allocating default (ponylang/ponyc#8692).
  {
    SCOPED_TRACE("trn union normalizes box member to ref");
    const char* src =
      "use @pony_os_errno[I32]()\n"
      "\n"
      "class Cell[T]\n"
      "  new create() => None\n"
      "\n"
      "class A\n"
      "  new trn create() => None\n"
      "  fun \\noalloc\\ trn m[X](x: X): U32\n"
      "    iftype X <: Cell[String box] ref => 1\n"
      "  fun trn m[X](x: X): U32 => 0\n"
      "\n"
      "class B\n"
      "  new trn create() => None\n"
      "  fun \\noalloc\\ box m[X](x: X): U32\n"
      "    iftype X <: Cell[this->String ref] ref => 2\n"
      "  fun box m[X](x: X): U32 =>\n"
      "    @pony_os_errno()\n"
      "    0\n"
      "\n"
      "primitive Caller\n"
      "  fun call(u: (A trn | B trn), c: Cell[String box] ref): U32 =>\n"
      "    (consume u).m[Cell[String box] ref](c)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let a: (A trn | B trn) = recover trn A end\n"
      "    let b: (A trn | B trn) = recover trn B end\n"
      "    Caller.call(consume a, Cell[String box])\n"
      "    Caller.call(consume b, Cell[String box])";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // A `box` call on `((T & I) | U) box` where T declares `fun \noalloc\ ref m`
  // must not treat T's `ref` method as guaranteeing `\noalloc\` for a `box`
  // receiver on primitive P (whose `ref` method has PONY_ATTR_NEEDS_FFI but
  // whose `box` wrapper does not).
  {
    SCOPED_TRACE("box union rejects ref-only noalloc member");
    const char* src =
      "trait T\n"
      "  fun \\noalloc\\ ref m(): (U128 | String)\n"
      "\n"
      "interface I\n"
      "  fun box m(): (U128 | String)\n"
      "\n"
      "trait U\n"
      "  fun \\noalloc\\ box m(): (U128 | String)\n"
      "\n"
      "primitive P is T\n"
      "  fun \\noalloc\\ box m(): U128 => 42\n"
      "\n"
      "class C is U\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box m(): (U128 | String) => \"ok\"\n"
      "\n"
      "primitive Caller\n"
      "  fun call(x: ((T box & I box) | U box)): (U128 | String) => x.m()\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    Caller.call(P)\n"
      "    Caller.call(C)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocBareCallOnIntersectionOrderIndependent)
{
  // ponylang/ponyc#8688: parameterized trait T[U8] beside interface I when an
  // unrelated instantiation C[String] also satisfies I.
  for(const char* type : {"(I & T[U8])", "(T[U8] & I)"})
  {
    SCOPED_TRACE(std::string("parameterized trait ") + type);
    std::string x(type);
    std::string src =
      "trait T[A]\n"
      "  fun \\noalloc\\ @m(a: U128): U128\n"
      "\n"
      "interface I\n"
      "  fun @m(a: (U128 | None)): (U128 | None)\n"
      "\n"
      "class C[A] is T[A]\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | None)): U128 iftype A <: U8 =>\n"
      "    match a | let n: U128 => n else 0 end\n"
      "  fun \\noalloc\\ @m(a: (U128 | None)): U128 =>\n"
      "    match a | let n: U128 => n else 0 end\n"
      "\n";

    for(const char* name : {"D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is T[U8]\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None)): U128 =>\n"
        "    match a | let n: U128 => n else 0 end\n"
        "\n";
    }

    src +=
      "primitive P\n"
      "  fun \\noalloc\\ f[X: T[U8] ref](x: X, y: U128): U128 => x.m(y)\n"
      "  fun i(x: I, y: (U128 | None)): (U128 | None) => x.m(y)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[" + x + "](C[U8], 1)\n"
      "    P.f[" + x + "](D, 1)\n"
      "    P.f[" + x + "](E, 1)\n"
      "    P.f[" + x + "](F, 1)\n"
      "    P.f[" + x + "](G, 1)\n"
      "    P.i(C[String], 1)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Call checked against I (parameter (U128 | None)) with U128 argument narrows
  // parameter to T's U128 in both member orders.
  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("I-checked param ") + type);
    std::string x(type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128): U128\n"
      "\n"
      "interface I\n"
      "  fun @m(a: (U128 | None)): U128\n"
      "\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None)): U128 =>\n"
        "    match a | let n: U128 => n else 0 end\n"
        "\n";
    }

    src +=
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", y: U128): U128 => g[" + x + "](x, y)\n"
      "  fun g[X: I ref](x: X, y: U128): U128 => x.m(y)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f(") + name + ", 1)\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Incomparable method signatures (T takes U64 and returns U64; I takes
  // (U64 | None) and returns (U64 | None)): call checked against I narrows
  // both parameter and result to U64 in both member orders.
  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("incomparable method sigs ") + type);
    std::string x(type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U64): U64\n"
      "\n"
      "interface I\n"
      "  fun @m(a: (U64 | None)): (U64 | None)\n"
      "\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U64 | None)): U64 =>\n"
        "    match a | let n: U64 => n else 0 end\n"
        "\n";
    }

    src +=
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", a: U64): U64 => g[" + x + "](x, a)\n"
      "  fun g[X: I ref](x: X, a: U64): U64 =>\n"
      "    match x.m(a) | let n: U64 => n else 0 end\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f(") + name + ", 1)\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Incomparable union results ((U64 | String) vs (U64 | None)) meet to U64
  // in both member orders so the callee does not heap-box U64 on return.
  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("incomparable union results ") + type);
    std::string x(type);
    std::string src =
      "interface T\n"
      "  fun @m(a: U64): (U64 | String)\n"
      "\n"
      "interface I\n"
      "  fun @m(a: U64): (U64 | None)\n"
      "\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + "\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: U64): U64 => a\n"
        "\n";
    }

    src +=
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", a: U64): U64 => g[" + x + "](x, a)\n"
      "  fun g[X: I ref](x: X, a: U64): U64 =>\n"
      "    match x.m(a) | let n: U64 => n else 0 end\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f(") + name + ", 1)\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Bare None (`void` ABI) result narrowing: T returns None and I returns
  // (U64 | None). Both member orders keep the void ABI (`C$m_Qo`, no `_v`
  // suffix) and pass U128 unboxed.
  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("bare None result ") + type);
    std::string x(type);
    std::string src =
      "trait T\n"
      "  fun @m(a: U128): None\n"
      "\n"
      "interface I\n"
      "  fun @m(a: (U128 | None)): (U64 | None)\n"
      "\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is T\n"
        "  new create() => None\n"
        "  fun @m(a: (U128 | None)): None => None\n"
        "\n";
    }

    src +=
      "primitive P\n"
      "  fun f(x: " + x + ", a: U128): U64 => g[" + x + "](x, a)\n"
      "  fun \\noinline\\ g[X: I ref](x: X, a: U128): U64 =>\n"
      "    match x.m(a) | let n: U64 => n else 0 end\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f(") + name + ", 1)\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_g");
    auto mod = llvm::unwrap(compile->module);
    auto void_fn = mod->getFunction("C$m_Qo");
    ASSERT_NE(void_fn, nullptr);
    EXPECT_TRUE(void_fn->getReturnType()->isVoidTy());
    EXPECT_EQ(mod->getFunction("C$m_Qo_v"), nullptr);
    EXPECT_FALSE(runtime_function_is_called_from("pony_alloc_small", "P$box_g"))
      << "P.g unexpectedly boxed U128 for " << type;
    EXPECT_TRUE(has_indirect_call_matching("P$box_g",
      [](llvm::Type* ty) { return ty->isVoidTy(); }))
      << "P.g did not call void-returning bare slot";
  }

  // Tuple result and parameter element-wise narrowing in both member orders.
  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("tuple result elem ") + type);
    std::string x(type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U64): (U128, U64)\n"
      "\n"
      "interface I\n"
      "  fun @m(a: (U64 | None)): ((U128 | None), (U64 | None))\n"
      "\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U64 | None)): (U128, U64) =>\n"
        "    let n: U64 = match a | let v: U64 => v else 0 end\n"
        "    (1, n)\n"
        "\n";
    }

    src +=
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", a: U64): U128 => g[" + x + "](x, a)\n"
      "  fun g[X: I ref](x: X, a: U64): U128 =>\n"
      "    match x.m(a)._1 | let n: U128 => n else 0 end\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f(") + name + ", 1)\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("tuple param elem ") + type);
    std::string x(type);
    std::string src =
      "trait T\n"
      "  fun @m(a: (U128, U64)): U128\n"
      "\n"
      "interface I\n"
      "  fun @m(a: ((U128 | None), (U64 | None))): U128\n"
      "\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is T\n"
        "  new create() => None\n"
        "  fun @m(a: ((U128 | None), (U64 | None))): U128 =>\n"
        "    match a._1 | let n: U128 => n else 0 end\n"
        "\n";
    }

    src +=
      "primitive P\n"
      "  fun f(x: " + x + ", a: (U128, U64)): U128 => g[" + x + "](x, a)\n"
      "  fun \\noinline\\ g[X: I ref](x: X, a: (U128, U64)): U128 => x.m(a)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f(") + name + ", (1, 2))\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_g");
    EXPECT_FALSE(runtime_function_is_called_from("pony_alloc_small", "P$box_g"))
      << "P.g unexpectedly boxed tuple elements for " << type;
  }

  // Element 0 (U64) fits both members even though element 1 (Array[U8] val)
  // does not fit T (String); element 0 narrows to U64 in both member orders.
  for(const char* type : {"(T & I)", "(I & T)"})
  {
    SCOPED_TRACE(std::string("partial tuple elem ") + type);
    std::string x(type);
    std::string src =
      "trait T\n"
      "  fun @m(a: (U64, String)): U32\n"
      "\n"
      "interface I\n"
      "  fun @m(a: ((U64 | None), Array[U8] val)): U32\n"
      "\n"
      "class C1 is T\n"
      "  new create() => None\n"
      "  fun @m(a: ((U64 | None), (String | Array[U8] val))): U32 =>\n"
      "    match a._1 | let n: U64 => 1 else 7 end\n"
      "\n"
      "class C2 is T\n"
      "  new create() => None\n"
      "  fun @m(a: ((U64 | None), (String | Array[U8] val))): U32 =>\n"
      "    match a._1 | let n: U64 => 2 else 8 end\n"
      "\n"
      "primitive P\n"
      "  fun f(x: " + x + ", y: Array[U8] val): U32 =>\n"
      "    g[" + x + "](x, y)\n"
      "  fun \\noinline\\ g[X: I ref](x: X, y: Array[U8] val): U32 =>\n"
      "    x.m((3, y))\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let y: Array[U8] val = recover Array[U8] end\n"
      "    P.f(C1, y)\n"
      "    P.f(C2, y)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_g");
    EXPECT_FALSE(runtime_function_is_called_from("pony_alloc_small", "P$box_g"))
      << "P.g unexpectedly boxed U64 element for " << type;
  }

  // Single concrete subtype whose own bare method takes a wider boxed union
  // than the call slot: single-subtype devirtualization resolves the subtype's
  // forwarding wrapper in both member orders (including when ObjectT accepts
  // U64 or when the call passes a tuple beside a non-tuple member).
  for(const char* type : {"(ObjectT & ObjectI)", "(ObjectI & ObjectT)"})
  {
    SCOPED_TRACE(std::string("single-subtype devirt disjoint ") + type);
    std::string x(type);
    std::string src =
      "interface val Named\n"
      "  fun name(): String\n"
      "\n"
      "trait ObjectT\n"
      "  fun \\noalloc\\ @m(a: Named): U32\n"
      "\n"
      "trait ObjectI\n"
      "  fun @m(a: U64): U32\n"
      "\n"
      "class Obj is (ObjectT & ObjectI)\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (Named | U64)): U32 =>\n"
      "    match a | let n: U64 => 1 else 0 end\n"
      "\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", n: U64): U32 => g[" + x + "](x, n)\n"
      "  fun g[X: ObjectI ref](x: X, n: U64): U32 => x.m(n)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(Obj, 4)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* type : {"(ObjectT & ObjectI)", "(ObjectI & ObjectT)"})
  {
    SCOPED_TRACE(std::string("single-subtype devirt wider accepting ") + type);
    std::string x(type);
    std::string src =
      "interface val Named\n"
      "  fun name(): String\n"
      "\n"
      "trait ObjectT\n"
      "  fun \\noalloc\\ @m(a: (Named | U64)): U32\n"
      "\n"
      "trait ObjectI\n"
      "  fun @m(a: U64): U32\n"
      "\n"
      "class Obj is (ObjectT & ObjectI)\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (Named | U64)): U32 =>\n"
      "    match a | let n: U64 => 1 else 0 end\n"
      "\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", n: U64): U32 => g[" + x + "](x, n)\n"
      "  fun g[X: ObjectI ref](x: X, n: U64): U32 => x.m(n)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(Obj, 4)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* type : {"(T & I)", "(I & T)"})
  {
    SCOPED_TRACE(std::string("single-subtype devirt tuple vs string ") + type);
    std::string x(type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: String): U32\n"
      "\n"
      "trait I\n"
      "  fun @m(a: (U128, U128)): U32\n"
      "\n"
      "class C is (T & I)\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (String | (U128, U128))): U32 =>\n"
      "    match a | let s: String => 0 else 1 end\n"
      "\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", a: (U128, U128)): U32 =>\n"
      "    g[" + x + "](x, a)\n"
      "  fun g[X: I ref](x: X, a: (U128, U128)): U32 => x.m(a)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C, (1, 2))";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // A non-accepting \noalloc\ member U (taking String) must not widen U128
  // to (U128 | String) across any permutation of (T, I, U).
  for(const char* type : {
    "(T & I & U)", "(T & U & I)", "(I & T & U)",
    "(I & U & T)", "(U & T & I)", "(U & I & T)"})
  {
    SCOPED_TRACE(std::string("noalloc accepting resists widen ") + type);
    std::string x(type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128): U128\n"
      "\n"
      "interface I\n"
      "  fun @m(a: (U128 | None)): U128\n"
      "\n"
      "trait U\n"
      "  fun \\noalloc\\ @m(a: String): U128\n"
      "\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is (T & U)\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None | String)): U128 =>\n"
        "    match a | let n: U128 => n else 0 end\n"
        "\n";
    }

    src +=
      "primitive P\n"
      "  fun \\noalloc\\ f[X: T ref](x: X, y: U128): U128 => x.m(y)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f[") + x + "](" + name + ", 1)\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Union of intersections and type-alias-wrapped intersections exercise union
  // arm joining, type-parameter reification (`A = U128`), and alias unfolding
  // scope re-attachment; calling through `g[X: Base ref]` gives checked result
  // `(U128 | None)` so narrowing to `U128` is required.
  for(const char* type : {
    "((I & T[U128]) | S)",
    "((T[U128] & I) | S)",
    "(TI1 | S)",
    "(TI2 | S)"})
  {
    SCOPED_TRACE(std::string("union & alias ") + type);
    std::string x(type);
    std::string src =
      "type TI1 is (I & T[U128])\n"
      "type TI2 is (T[U128] & I)\n"
      "\n"
      "trait T[A: Any val]\n"
      "  fun \\noalloc\\ @m(a: A): A\n"
      "\n"
      "interface I\n"
      "  fun @m(a: (U128 | None)): (U128 | None)\n"
      "\n"
      "interface Base\n"
      "  fun @m(a: U128): (U128 | None)\n"
      "\n"
      "trait S\n"
      "  fun \\noalloc\\ @m(a: U128): U128\n"
      "\n";

    for(const char* name : {"C", "D", "E"})
    {
      src += std::string("class ") + name + " is T[U128]\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None)): U128 =>\n"
        "    match a | let n: U128 => n else 0 end\n"
        "\n";
    }

    for(const char* name : {"F", "G"})
    {
      src += std::string("class ") + name + " is S\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: U128): U128 => a\n"
        "\n";
    }

    src +=
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", y: U128): U128 =>\n"
      "    g[" + x + "](x, y)\n"
      "  fun \\noinline\\ g[X: Base ref](x: X, y: U128): U128 =>\n"
      "    match x.m(y) | let n: U128 => n else 0 end\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C, 1)\n"
      "    P.f(D, 1)\n"
      "    P.f(E, 1)\n"
      "    P.f(F, 1)\n"
      "    P.f(G, 1)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_g");
    EXPECT_TRUE(has_indirect_call_returning_i128("P$box_g"))
      << "P.g did not narrow indirect call result to i128 for " << type;
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Non-generic bare call in both member orders.
  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("non-generic ") + type);
    std::string x(type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128): U128\n"
      "\n"
      "interface I\n"
      "  fun @m(a: (U128 | None)): U128\n"
      "\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None)): U128 =>\n"
        "    match a | let n: U128 => n else 0 end\n"
        "\n";
    }

    src +=
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", y: U128): U128 => g(x, y)\n"
      "  fun g(x: " + x + ", y: U128): U128 => x.m(y)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f(") + name + ", 1)\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Mismatched parameter count member (T1 takes 1 param; I and T2 take 2).
  for(const char* type : {"(T1 & I & T2)", "(I & T1 & T2)", "(T2 & T1 & I)"})
  {
    SCOPED_TRACE(std::string("mismatched param count ") + type);
    std::string x(type);
    std::string src =
      "interface T1\n"
      "  fun @m(a: U128): U128\n"
      "\n"
      "trait T2\n"
      "  fun \\noalloc\\ @m(a: U128, b: U64): U128\n"
      "\n"
      "interface I\n"
      "  fun @m(a: (U128 | None), b: U64): (U128 | None)\n"
      "\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", y: U128): U128 => g[" + x + "](x, y)\n"
      "  fun \\noinline\\ g[X: I ref](x: X, y: U128): U128 =>\n"
      "    match x.m(y, 2) | let n: U128 => n else 0 end\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let x: (" + x + " | None) = None\n"
      "    match x\n"
      "    | let v: " + x + " => P.f(v, 1)\n"
      "    end";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_g");
    EXPECT_TRUE(has_indirect_call_returning_i128("P$box_g"))
      << "P.g did not narrow indirect call result to i128 for " << type;
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Member with an undecided iftype guard inside a union of intersections is
  // skipped without error while remaining members narrow from checked
  // `Base` result `(U128 | None)` to `U128` in all member orders.
  for(const char* type : {
    "((U[GrowBare[U8]] & I & T) | S)",
    "((I & U[GrowBare[U8]] & T) | S)",
    "((T & U[GrowBare[U8]] & I) | S)"})
  {
    SCOPED_TRACE(std::string("undecided iftype member ") + type);
    std::string x(type);
    std::string src =
      "class W[X]\n"
      "interface LoopI\n"
      "  fun f(): LoopI\n"
      "\n"
      "class GrowBare[X]\n"
      "  fun f(): GrowBare[W[X]] => GrowBare[W[X]]\n"
      "\n"
      "trait U[A]\n"
      "  fun @m(a: (U128 | None)): (U128 | None) iftype A <: LoopI => a\n"
      "  fun @m(a: (U128 | None)): (U128 | None) => a\n"
      "\n"
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128): U128\n"
      "\n"
      "interface I\n"
      "  fun @m(a: (U128 | None)): (U128 | None)\n"
      "\n"
      "interface Base\n"
      "  fun @m(a: U128): (U128 | None)\n"
      "\n"
      "trait S\n"
      "  fun \\noalloc\\ @m(a: U128): U128\n"
      "\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", y: U128): U128 =>\n"
      "    g[" + x + "](x, y)\n"
      "  fun \\noinline\\ g[X: Base ref](x: X, y: U128): U128 =>\n"
      "    match x.m(y) | let n: U128 => n else 0 end\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let x: (" + x + " | None) = None\n"
      "    match x\n"
      "    | let v: " + x + " => P.f(v, 1)\n"
      "    end";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_g");
    EXPECT_TRUE(has_indirect_call_returning_i128("P$box_g"))
      << "P.g did not narrow indirect call result to i128 for " << type;
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocBareAnchorNotPropagatedToSubtypes)
{
  // (a) Generic bare method on an intersection where T rejects the call's type
  // argument K2: ponyc must not emit an uncalled anchor forwarding wrapper
  // (`C$m__K2_val_Qo_v`) on C in either member order.
  for(const char* type : {"(T & I)", "(I & T)"})
  {
    SCOPED_TRACE(std::string("rejected typearg ") + type);
    std::string x(type);
    std::string src =
      "trait val V1\n"
      "trait val V2\n"
      "primitive K2 is V2\n"
      "\n"
      "trait T\n"
      "  fun \\noalloc\\ @m[Z: V1](a: U128): (U128 | None)\n"
      "\n"
      "interface I\n"
      "  fun @m[Z: V2](a: (U128 | None)): Any val\n"
      "\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m[Z: Any val](a: (U128 | None)): (U128 | None) => a\n"
      "\n"
      "primitive P\n"
      "  fun f(x: " + x + "): Any val => g[" + x + "](x)\n"
      "  fun g[X: I ref](x: X): Any val => x.m[K2](None)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
    auto mod = llvm::unwrap(compile->module);
    EXPECT_EQ(mod->getFunction("C$m__K2_val_Qo_v"), nullptr)
      << "Uncalled anchor wrapper emitted on C for " << type;
    EXPECT_NE(mod->getFunction("C$m__K2_val_oo_v"), nullptr)
      << "Expected checked wrapper C$m__K2_val_oo_v on C for " << type;
  }

  // (b) Union containing an intersection where S's method takes (U128 | None):
  // T's uncalled U128 anchor must not enter r_mangled or emit a U128
  // forwarding wrapper (`C$m_Qo_v`) on C in either member order.
  for(const char* type : {"((T & I) | S)", "((I & T) | S)"})
  {
    SCOPED_TRACE(std::string("union with isect ") + type);
    std::string x(type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128): (U128 | None)\n"
      "\n"
      "interface I\n"
      "  fun @m(a: (U128 | None)): Any val\n"
      "\n"
      "trait S\n"
      "  fun \\noalloc\\ @m(a: (U128 | None)): (U128 | None)\n"
      "\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | None)): (U128 | None) => a\n"
      "\n"
      "class D is S\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | None)): (U128 | None) => a\n"
      "\n"
      "primitive P\n"
      "  fun f(x: " + x + "): Any val => g[" + x + "](x)\n"
      "  fun g[X: (I ref | S ref)](x: X): Any val => x.m(None)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
    auto mod = llvm::unwrap(compile->module);
    EXPECT_EQ(mod->getFunction("C$m_Qo_v"), nullptr)
      << "Uncalled anchor wrapper emitted on C for " << type;
    EXPECT_NE(mod->getFunction("C$m_oo_v"), nullptr)
      << "Expected checked wrapper C$m_oo_v on C for " << type;
  }
}

TEST_F(NoAllocLTOTest, NoAllocBareAddressofPreservesCheckedABI)
{
  // `addressof x.m` on a bare intersection method preserves the exact checked
  // C ABI without narrowing parameters or results, even when a narrowed call
  // exists on the same anchor.
  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("addressof exact param C ABI ") + type);
    std::string x(type);
    std::string src =
      "use @ext[None](fn: @{((U128 | None)): (U64 | None)})\n"
      "\n"
      "trait T\n"
      "  fun @m(a: U128): (U64 | None)\n"
      "\n"
      "interface I\n"
      "  fun @m(a: (U128 | None)): (U64 | None)\n"
      "\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun @m(a: (U128 | None)): U64 => 1\n"
      "\n"
      "primitive P\n"
      "  fun \\noinline\\ f(x: " + x + ") => @ext(addressof x.m)\n"
      "  fun call_narrow(x: " + x + ", y: U128): (U64 | None) =>\n"
      "    g[" + x + "](x, y)\n"
      "  fun g[X: I ref](x: X, y: U128): (U64 | None) => x.m(y)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.call_narrow(C, 1)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_f");
    auto mod = llvm::unwrap(compile->module);
    auto expected_fn = mod->getFunction("C$m_oo_v");
    ASSERT_NE(expected_fn, nullptr);
    EXPECT_NE(mod->getFunction("C$m_Qo_v"), nullptr);
    EXPECT_TRUE(passes_fn_to_ext("P$box_f", expected_fn))
      << "addressof x.m did not pass C$m_oo_v for " << type;
  }

  // One member returns `(U64 | None)` and the other `U64`, so `addressof x.m`
  // passes a function that returns `U64`, `C$m_oW_v`, in both member orders.
  // The narrowed call emits `C$m_QW_v`.
  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("addressof exact result C ABI ") + type);
    bool i_first = (type[1] == 'I');
    std::string x(type);
    std::string t_sig = i_first ? "fun @m(a: U128): U64\n" :
      "fun @m(a: (U128 | None)): (U64 | None)\n";
    std::string i_sig = i_first ? "fun @m(a: (U128 | None)): (U64 | None)\n" :
      "fun @m(a: U128): U64\n";
    std::string bound = i_first ? "I ref" : "T ref";
    std::string src =
      "use @ext[None](fn: @{((U128 | None)): U64})\n"
      "\n"
      "trait T\n  " + t_sig +
      "\n"
      "interface I\n  " + i_sig +
      "\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun @m(a: (U128 | None)): U64 => 1\n"
      "\n"
      "primitive P\n"
      "  fun \\noinline\\ f(x: " + x + ") => @ext(addressof x.m)\n"
      "  fun call_narrow(x: " + x + ", y: U128): (U64 | None) =>\n"
      "    g[" + x + "](x, y)\n"
      "  fun g[X: " + bound + "](x: X, y: U128): (U64 | None) => x.m(y)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.call_narrow(C, 1)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_f");
    auto mod = llvm::unwrap(compile->module);
    auto expected_fn = mod->getFunction("C$m_oW_v");
    ASSERT_NE(expected_fn, nullptr);
    EXPECT_NE(mod->getFunction("C$m_QW_v"), nullptr);
    EXPECT_TRUE(passes_fn_to_ext("P$box_f", expected_fn))
      << "addressof x.m did not pass C$m_oW_v for " << type;
  }
}

TEST_F(NoAllocLTOTest, NoAllocBareForwardingDoesNotInheritInlinePolicy)
{
  // Forwarding wrappers must not inherit \noinline\, \inline\, or
  // \inline(N)\ from either intersection member in either member order.
  for(const char* ann : {"noinline", "inline", "inline(100)"})
  {
    for(const char* type : {"(T & I)", "(I & T)"})
    {
      SCOPED_TRACE(std::string("forwarding inline policy ") + ann + " " + type);
      std::string x(type);
      std::string src =
        std::string("interface val Named\n"
        "  fun name(): String\n"
        "\n"
        "trait T\n"
        "  fun \\noalloc, ") + ann + "\\ @m(a: Named): U32\n"
        "\n"
        "trait I\n"
        "  fun \\" + ann + "\\ @m(a: U64): U32\n"
        "\n"
        "class Obj is (T & I)\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (Named | U64)): U32 =>\n"
        "    match a | let n: U64 => 1 else 0 end\n"
        "\n"
        "primitive P\n"
        "  fun \\noalloc\\ f(x: " + x + ", n: U64): U32 =>\n"
        "    g[" + x + "](x, n)\n"
        "  fun g[X: I ref](x: X, n: U64): U32 => x.m(n)\n"
        "\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.f(Obj, 4)";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      auto mod = llvm::unwrap(compile->module);
      auto fwd = mod->getFunction("Obj$m_WI_v");
      ASSERT_NE(fwd, nullptr);
      EXPECT_FALSE(fwd->hasFnAttribute(llvm::Attribute::NoInline))
        << "Forwarding wrapper inherited noinline for " << type;
      EXPECT_FALSE(fwd->hasFnAttribute(llvm::Attribute::AlwaysInline))
        << "Forwarding wrapper inherited alwaysinline for " << type;
      EXPECT_FALSE(fwd->hasFnAttribute("function-inline-threshold"))
        << "Forwarding wrapper inherited inline threshold for " << type;
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }
  }
}

TEST_F(NoAllocLTOTest, NoAllocBareCallThreeMemberMeetOrderIndependent)
{
  // Three-member union meet: (U128 | String) & (U128 | One) & (U128 | None)
  // narrows to U128 in all 6 permutations of (M1, M2, M3) without boxing.
  {
    std::string types =
      "interface val One\n"
      "  fun one(): U8\n"
      "\n"
      "trait M1\n"
      "  fun @m(a: (U128 | String)): U128\n"
      "\n"
      "trait M2\n"
      "  fun @m(a: (U128 | One)): U128\n"
      "\n"
      "trait M3\n"
      "  fun @m(a: (U128 | None)): U128\n"
      "\n"
      "interface I\n"
      "  fun @m(a: Any val): U128\n"
      "\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      types += std::string("class ") + name + " is (M1 & M2 & M3)\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: Any val): U128 =>\n"
        "    match a | let n: U128 => n else 0 end\n"
        "\n";
    }

    for(const char* type : {
      "(I & M1 & M2 & M3)",
      "(I & M1 & M3 & M2)",
      "(I & M2 & M1 & M3)",
      "(I & M2 & M3 & M1)",
      "(I & M3 & M1 & M2)",
      "(I & M3 & M2 & M1)"})
    {
      SCOPED_TRACE(std::string("3-member meet ") + type);
      std::string x(type);
      std::string src = types +
        "primitive P\n"
        "  fun f(x: " + x + ", y: U128): U128 => g[" + x + "](x, y)\n"
        "  fun \\noinline\\ g[X: I ref](x: X, y: U128): U128 => x.m(y)\n"
        "\n"
        "actor Main\n"
        "  new create(env: Env) =>\n";

      for(const char* name : {"C", "D", "E", "F", "G"})
        src += std::string("    P.f(") + name + ", 1)\n";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
      assert_defined_function("P$box_g");
      EXPECT_FALSE(runtime_function_is_called_from("pony_alloc_small",
        "P$box_g")) << "P.g unexpectedly boxed U128 for " << type;
    }
  }

  // Two incomparable abstract interfaces inside a tuple parameter:
  // (U8, One) & (U8, Two) under checked (U8, Any val) keeps (U8, Any val)
  // without emitting an extra (U8, (One & Two)) wrapper on C.
  for(const char* type : {"(M1 & M2 & I)", "(M2 & M1 & I)"})
  {
    SCOPED_TRACE(std::string("tuple abstract meet ") + type);
    std::string x(type);
    std::string src =
      "interface val One\n"
      "  fun one(): U8\n"
      "\n"
      "interface val Two\n"
      "  fun two(): U8\n"
      "\n"
      "class val Both is (One & Two)\n"
      "  new val create() => None\n"
      "  fun one(): U8 => 1\n"
      "  fun two(): U8 => 2\n"
      "\n"
      "trait M1\n"
      "  fun \\noalloc\\ @m(a: (U8, One)): U8\n"
      "\n"
      "trait M2\n"
      "  fun @m(a: (U8, Two)): U8\n"
      "\n"
      "interface I\n"
      "  fun @m(a: (U8, Any val)): U8\n"
      "\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is (M1 & M2)\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U8, Any val)): U8 => a._1\n"
        "\n";
    }

    src +=
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", b: Both): U8 => g[" + x + "](x, b)\n"
      "  fun g[X: I ref](x: X, b: Both): U8 => x.m((1, b))\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f(") + name + ", Both)\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
    bool saw_c_m = false;
    for(auto &fn : *llvm::unwrap(compile->module))
    {
      if(fn.getName().starts_with("C$m_") && !fn.isDeclaration())
      {
        saw_c_m = true;
        EXPECT_FALSE(fn.getName().contains("One") &&
          fn.getName().contains("Two"))
          << "Unexpected narrowed intersection wrapper "
          << fn.getName().str() << " on C for " << type;
      }
    }
    EXPECT_TRUE(saw_c_m);
  }

  // Disjoint return types (M1: U128, M2: U64, I: Any val): both member orders
  // fall back to checked (Any val) and call a pointer-returning vtable slot
  // without boxing in P.g.
  for(const char* type : {"(M1 & M2 & I)", "(M2 & M1 & I)"})
  {
    SCOPED_TRACE(std::string("disjoint results ") + type);
    std::string x(type);
    std::string src =
      "interface M1\n"
      "  fun @m(): U128\n"
      "\n"
      "interface M2\n"
      "  fun @m(): U64\n"
      "\n"
      "interface I\n"
      "  fun @m(): Any val\n"
      "\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + "): Any val => g[" + x + "](x)\n"
      "  fun \\noinline\\ g[X: I ref](x: X): Any val => x.m()\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let x: (" + x + " | None) = None\n"
      "    match x\n"
      "    | let v: " + x + " => P.f(v)\n"
      "    end";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
    assert_defined_function("P$box_g");
    EXPECT_TRUE(has_indirect_call_returning_ptr("P$box_g"))
      << "P.g did not call pointer-returning slot for " << type;
    EXPECT_FALSE(runtime_function_is_called_from("pony_alloc_small",
      "P$box_g")) << "P.g unexpectedly boxed result for " << type;
  }

  // Capability meet across abstract members with unions:
  // (U128 | One box) & (U128 | Two val) & (U128 | None) narrows to U128 in
  // every member order.
  for(const char* type : {
    "(I & M1 & M2 & M3)",
    "(I & M2 & M1 & M3)",
    "(I & M3 & M2 & M1)"})
  {
    SCOPED_TRACE(std::string("cap meet ") + type);
    std::string x(type);
    std::string src =
      "interface One\n"
      "  fun box one(): U8\n"
      "\n"
      "interface Two\n"
      "  fun val two(): U8\n"
      "\n"
      "trait M1\n"
      "  fun @m(a: (U128 | One box)): U128\n"
      "\n"
      "trait M2\n"
      "  fun @m(a: (U128 | Two val)): U128\n"
      "\n"
      "trait M3\n"
      "  fun @m(a: (U128 | None)): U128\n"
      "\n"
      "interface I\n"
      "  fun @m(a: Any box): U128\n"
      "\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is (M1 & M2 & M3)\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: Any box): U128 => 1\n"
        "\n";
    }

    src +=
      "primitive P\n"
      "  fun f(x: " + x + ", y: U128): U128 => g[" + x + "](x, y)\n"
      "  fun \\noinline\\ g[X: I ref](x: X, y: U128): U128 => x.m(y)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f(") + name + ", 1)\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
    assert_defined_function("P$box_g");
    EXPECT_FALSE(runtime_function_is_called_from("pony_alloc_small",
      "P$box_g")) << "P.g unexpectedly boxed U128 for " << type;
  }
}

TEST_P(NoAllocTargetTest, NoAllocBareCallMeetEdgeCases)
{
  // Expansive recursive generic where is_subtype(Grow[U8], LoopI) stops as
  // false while reach_subtype_never_related(Grow[U8], LoopI) is also false:
  // meeting (U128 | Grow[U8]) & (U128 | LoopI) or (None | Grow[U8]) &
  // (None | LoopI) must keep Grow[U8] and not narrow to U128 or void None.
  for(const char* type : {"(I & T1 & T2)", "(I & T2 & T1)"})
  {
    SCOPED_TRACE(std::string("recursive generic U128 ") + type);
    std::string x(type);
    std::string src =
      "class val W[X]\n"
      "interface val LoopI\n"
      "  fun f(): LoopI\n"
      "\n"
      "class val Grow[X]\n"
      "  new val create() => None\n"
      "  fun f(): Grow[W[X]] => Grow[W[X]]\n"
      "\n"
      "trait T1\n"
      "  fun @m(): (U128 | Grow[U8])\n"
      "\n"
      "trait T2\n"
      "  fun @m(): (U128 | LoopI)\n"
      "\n"
      "interface I\n"
      "  fun @m(): Any val\n"
      "\n"
      "class C is (T1 & T2)\n"
      "  new create() => None\n"
      "  fun @m(): U128 => 1\n"
      "\n"
      "class D is (T1 & T2)\n"
      "  new create() => None\n"
      "  fun @m(): U128 => 2\n"
      "\n"
      "primitive P\n"
      "  fun f(x: " + x + "): Any val => g[" + x + "](x)\n"
      "  fun \\noinline\\ g[X: I ref](x: X): Any val => x.m()\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    // C's own method is C$m_Q_v; the forwarding wrapper C$m_o_v only exists
    // when the call keeps Any val (pointer) instead of narrowing to U128.
    EXPECT_NE(mod->getFunction("C$m_o_v"), nullptr)
      << "Pointer arm Grow[U8] was wrongly dropped to U128 for " << type;
  }

  for(const char* type : {"(I & T1 & T2)", "(I & T2 & T1)"})
  {
    SCOPED_TRACE(std::string("recursive generic None ") + type);
    std::string x(type);
    std::string src =
      "class val W[X]\n"
      "interface val LoopI\n"
      "  fun f(): LoopI\n"
      "\n"
      "class val Grow[X]\n"
      "  new val create() => None\n"
      "  fun f(): Grow[W[X]] => Grow[W[X]]\n"
      "\n"
      "trait T1\n"
      "  fun @m(): (None | Grow[U8])\n"
      "\n"
      "trait T2\n"
      "  fun @m(): (None | LoopI)\n"
      "\n"
      "interface I\n"
      "  fun @m(): Any val\n"
      "\n"
      "class C is (T1 & T2)\n"
      "  new create() => None\n"
      "  fun @m(): None => None\n"
      "\n"
      "class D is (T1 & T2)\n"
      "  new create() => None\n"
      "  fun @m(): None => None\n"
      "\n"
      "primitive P\n"
      "  fun f(x: " + x + "): Any val => g[" + x + "](x)\n"
      "  fun \\noinline\\ g[X: I ref](x: X): Any val => x.m()\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    // C's own method is C$m_o (void); the forwarding wrapper C$m_o_v only
    // exists when the call keeps Any val instead of narrowing to void None.
    EXPECT_NE(mod->getFunction("C$m_o_v"), nullptr)
      << "Pointer arm Grow[U8] was wrongly dropped to void None for " << type;
  }

  // Beside a type that differs only in a `^`, meeting
  // (U128 | Wrap[String iso^]) & (U128 | Wrap[String iso^]) must not drop Wrap
  // and narrow to U128 in either member order.
  for(const char* pair : {"(I & T1[X] & T2)", "(I & T2 & T1[X])"})
  {
    SCOPED_TRACE(std::string("iso^ union arm ") + pair);
    std::string with_iso(pair);
    with_iso.replace(with_iso.find("X"), 1, "String iso");
    std::string with_eph(pair);
    with_eph.replace(with_eph.find("X"), 1, "String iso^");
    std::string src =
      "class val Wrap[X: #any*]\n"
      "  new val create() => None\n"
      "\n"
      "interface T1[X: #any*]\n"
      "  fun @m(): (U128 | Wrap[X])\n"
      "\n"
      "interface T2\n"
      "  fun @m(): (U128 | Wrap[String iso^])\n"
      "\n"
      "interface I\n"
      "  fun @m(): Any val\n"
      "\n"
      "class C\n"
      "  new create() => None\n"
      "  fun @m(): Wrap[String iso^] => Wrap[String iso^]\n"
      "\n"
      "class D\n"
      "  new create() => None\n"
      "  fun @m(): Wrap[String iso^] => Wrap[String iso^]\n"
      "\n"
      "primitive P\n"
      "  fun seed(x: (" + with_iso + " | None)) => None\n"
      "  fun f(x: " + with_eph + "): Any val => g[" + with_eph + "](x)\n"
      "  fun \\noinline\\ g[X: I ref](x: X): Any val => x.m()\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.seed(None)\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    EXPECT_EQ(mod->getFunction("C$m_Q_v"), nullptr)
      << "Pointer arm Wrap was wrongly dropped to U128 for " << pair;
    EXPECT_NE(mod->getFunction("C$m_o_v"), nullptr)
      << "Expected pointer-returning C$m_o_v for " << pair;
  }

  // FFI-forged primitive capability on return: `(U128 | None)` &
  // `(U128 | Any ref)` on a result slot must keep pointer ABI so an FFI
  // `None iso^` return is never unboxed as U128.
  for(const char* type : {"(I & M1 & M2)", "(I & M2 & M1)"})
  {
    SCOPED_TRACE(std::string("FFI None iso^ return ") + type);
    std::string x(type);
    std::string src =
      "use @make_none_iso[None iso^]()\n"
      "trait M1\n"
      "  fun @m(): (U128 | None)\n"
      "trait M2\n"
      "  fun @m(): (U128 | Any ref)\n"
      "interface I\n"
      "  fun @m(): Any tag\n"
      "class C is (M1 & M2)\n"
      "  new create() => None\n"
      "  fun @m(): (U128 | None iso^) => @make_none_iso()\n"
      "class D is (M1 & M2)\n"
      "  new create() => None\n"
      "  fun @m(): (U128 | None iso^) => @make_none_iso()\n"
      "primitive P\n"
      "  fun f(x: " + x + "): Any tag => g[" + x + "](x)\n"
      "  fun \\noinline\\ g[X: I ref](x: X): Any tag => x.m()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    EXPECT_EQ(mod->getFunction("C$m_Q_v"), nullptr)
      << "FFI-reachable None iso^ return was dropped to U128 for " << type;
    EXPECT_NE(mod->getFunction("C$m_o_v"), nullptr);
  }

  // Intersection operand met with multiple union members:
  // (A & B) & (U128 | String) & (U128 | None) narrows to U128 in all member
  // orders.
  for(const char* type : {
    "(I & M1 & M2 & M3)",
    "(I & M2 & M3 & M1)",
    "(I & M3 & M1 & M2)"})
  {
    SCOPED_TRACE(std::string("isect-and-unions ") + type);
    std::string x(type);
    std::string src =
      "interface val A\n"
      "  fun add(y: U128): U128\n"
      "interface val B\n"
      "  fun sub(y: U128): U128\n"
      "trait M1\n"
      "  fun @m(x: (A & B)): U128\n"
      "trait M2\n"
      "  fun @m(x: (U128 | String)): U128\n"
      "trait M3\n"
      "  fun @m(x: (U128 | None)): U128\n"
      "interface I\n"
      "  fun @m(x: Any val): U128\n"
      "\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is (M1 & M2 & M3)\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(x: Any val): U128 =>\n"
        "    match x | let n: U128 => n else 0 end\n"
        "\n";
    }

    src +=
      "primitive P\n"
      "  fun f(x: " + x + ", y: U128): U128 => g[" + x + "](x, y)\n"
      "  fun \\noinline\\ g[X: I ref](x: X, y: U128): U128 => x.m(y)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f(") + name + ", 1)\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
    assert_defined_function("P$box_g");
    EXPECT_FALSE(runtime_function_is_called_from("pony_alloc_small",
      "P$box_g")) << "P.g unexpectedly boxed U128 for " << type;
  }

  // Union arm-count sorting: two 9-arm interface unions beside a 3-arm
  // concrete union would exceed MEET_MAX_UNION_ARMS (1 + 8*8 = 65 > 64) if
  // M1 and M2 met first; sorting M3 first collapses to U128 in all member
  // orders, and >16 intersection members exercise pool buffer allocation in
  // both `collect_narrowed_walk` (>8) and `fold_narrowed_isect` (>16).
  for(const char* type : {
    "(I & M1 & M2 & M3 & N1 & N2 & N3 & N4 & N5 & N6 & N7 & N8 & N9 & N10"
      " & N11 & N12 & N13)",
    "(I & M1 & M3 & M2 & N1 & N2 & N3 & N4 & N5 & N6 & N7 & N8 & N9 & N10"
      " & N11 & N12 & N13)",
    "(I & M2 & M1 & M3 & N1 & N2 & N3 & N4 & N5 & N6 & N7 & N8 & N9 & N10"
      " & N11 & N12 & N13)"})
  {
    SCOPED_TRACE(std::string("sorted union arm count ") + type);
    std::string x(type);
    std::string src;
    for(int i = 1; i <= 8; i++)
    {
      std::string s = std::to_string(i);
      src += "interface val UA" + s + "\n  fun fa" + s + "(): U8\n";
      src += "interface val UB" + s + "\n  fun fb" + s + "(): U8\n";
    }
    src += "class val E1\n  new val create() => None\n";
    src += "class val E2\n  new val create() => None\n";
    src +=
      "trait M1\n"
      "  fun @m(a: (U128 | UA1 | UA2 | UA3 | UA4 | UA5 | UA6 | UA7 | UA8)):"
        " U128\n"
      "trait M2\n"
      "  fun @m(a: (U128 | UB1 | UB2 | UB3 | UB4 | UB5 | UB6 | UB7 | UB8)):"
        " U128\n"
      "trait M3\n"
      "  fun @m(a: (U128 | E1 | E2)): U128\n";
    for(int i = 1; i <= 13; i++)
      src += "interface N" + std::to_string(i) +
        "\n  fun @m(a: Any val): U128\n";
    src += "interface I\n  fun @m(a: Any val): U128\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is (M1 & M2 & M3)\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: Any val): U128 =>\n"
        "    match a | let n: U128 => n else 0 end\n";
    }

    src +=
      "primitive P\n"
      "  fun f(x: " + x + ", y: U128): U128 => g[" + x + "](x, y) + g[" + x +
        "](x, y)\n"
      "  fun \\noinline\\ g[X: I ref](x: X, y: U128): U128 => x.m(y)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";
    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f(") + name + ", 1)\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
    assert_defined_function("P$box_g");
    EXPECT_FALSE(runtime_function_is_called_from("pony_alloc_small",
      "P$box_g")) << "P.g unexpectedly boxed U128 for " << type;
  }

  // Mutually-subtype types: `(A1 & A2)` where `A1 is A2` and `A1` are subtypes
  // of each other; meet tie-breaks to the trait `A1` over the intersection
  // `(A1 & A2)` in both orders, producing the same tuple-parameter method ABI.
  {
    std::string fwd_name[2];
    const char* orders[2] = {"(I & T1 & T2)", "(I & T2 & T1)"};

    for(int i = 0; i < 2; i++)
    {
      SCOPED_TRACE(std::string("mutual subtype tie-break ") + orders[i]);
      std::string x(orders[i]);
      std::string src =
        "trait val A2\n"
        "trait val A1 is A2\n"
        "class val K is A1\n"
        "  new val create() => None\n"
        "trait T1\n"
        "  fun @m(a: ((A1 & A2), U8)): U128\n"
        "trait T2\n"
        "  fun @m(a: (A1, U8)): U128\n"
        "interface I\n"
        "  fun @m(a: Any val): U128\n"
        "class C is (T1 & T2)\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: Any val): U128 => 1\n"
        "class D is (T1 & T2)\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: Any val): U128 => 2\n"
        "primitive P\n"
        "  fun f(x: " + x + ", k: K): U128 =>\n"
        "    let n: U8 = 1\n"
        "    g[" + x + "](x, (k, n))\n"
        "  fun \\noinline\\ g[X: I ref](x: X, y: (K, U8)): U128 => x.m(y)\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.f(C, K)\n"
        "    P.f(D, K)";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
      auto mod = llvm::unwrap(compile->module);
      for(auto &fn : *mod)
      {
        if(fn.getName().starts_with("C$m_2"))
        {
          fwd_name[i] = fn.getName().str();
          break;
        }
      }
      ASSERT_FALSE(fwd_name[i].empty())
        << "Missing tuple-parameter forwarding method on C for " << orders[i];
      EXPECT_EQ(fwd_name[i].find("A2"), std::string::npos)
        << "Expected tie-break to A1 instead of (A1 & A2), got " << fwd_name[i];
    }

    EXPECT_EQ(fwd_name[0], fwd_name[1]);
  }

  // Union arm-count cap: meeting M1..M3 (each 5 arms: None and 4 interfaces)
  // produces 1 + 4^3 = 65 > MEET_MAX_UNION_ARMS (64) surviving arms before
  // reaching M4 (None and 5 primitives), so overflow falls back to checked
  // `Any val` (`C$m_o_v`) instead of narrowing to void `None` (`C$m_o`). The
  // meet starts with the unions that have the fewest arms, so M4 has the most.
  // The meet with the third union is of an intersection and an interface.
  {
    std::string src;
    for(int i = 1; i <= 3; i++)
    {
      std::string s = std::to_string(i);
      std::string arms = "None";
      for(int k = 1; k <= 4; k++)
      {
        std::string name = s + "X" + std::to_string(k);
        src += "interface val L" + name + "\n  fun f" + name + "(): U8\n";
        arms += " | L" + name;
      }
      src += "trait M" + s + "\n  fun @m(): (" + arms + ")\n";
    }
    std::string primitives = "None";
    for(int k = 1; k <= 5; k++)
    {
      std::string name = "N" + std::to_string(k);
      src += "primitive " + name + "\n";
      primitives += " | " + name;
    }
    src +=
      "trait M4\n"
      "  fun @m(): (" + primitives + ")\n"
      "interface I\n"
      "  fun @m(): Any val\n"
      "class C is (M1 & M2 & M3 & M4)\n"
      "  new create() => None\n"
      "  fun @m(): None => None\n"
      "class D is (M1 & M2 & M3 & M4)\n"
      "  new create() => None\n"
      "  fun @m(): None => None\n"
      "primitive P\n"
      "  fun f(x: (I & M1 & M2 & M3 & M4)): Any val =>\n"
      "    g[(I & M1 & M2 & M3 & M4)](x)\n"
      "  fun \\noinline\\ g[X: I ref](x: X): Any val => x.m()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    // C's own method is C$m_o (void); the forwarding wrapper C$m_o_v only
    // exists when 64-arm union overflow falls back to checked `Any val`.
    EXPECT_NE(mod->getFunction("C$m_o_v"), nullptr)
      << "Expected 64-arm union cap overflow to fall back to Any val";
  }

  // Shared budget cap across nested aliased unions: two 11-arm unions (`None`
  // plus ten 10-arm aliases) exhaust the shared budget before narrowing to
  // `None`, falling back to checked `Any val` (`C$m_o_v`).
  {
    std::string src;
    for(int g = 1; g <= 10; g++)
    {
      std::string gs = std::to_string(g);
      std::string arms_a;
      std::string arms_b;
      for(int k = 1; k <= 10; k++)
      {
        std::string ks = std::to_string(k);
        src += "class val CA" + gs + "X" + ks +
          "\n  new val create() => None\n";
        src += "class val CB" + gs + "X" + ks +
          "\n  new val create() => None\n";
        if(k > 1)
        {
          arms_a += " | ";
          arms_b += " | ";
        }
        arms_a += "CA" + gs + "X" + ks;
        arms_b += "CB" + gs + "X" + ks;
      }
      src += "type GA" + gs + " is (" + arms_a + ")\n";
      src += "type GB" + gs + " is (" + arms_b + ")\n";
    }
    src +=
      "trait M1\n"
      "  fun @m(): (None | GA1 | GA2 | GA3 | GA4 | GA5 | GA6 | GA7 | GA8 | "
        "GA9 | GA10)\n"
      "trait M2\n"
      "  fun @m(): (None | GB1 | GB2 | GB3 | GB4 | GB5 | GB6 | GB7 | GB8 | "
        "GB9 | GB10)\n"
      "interface I\n"
      "  fun @m(): Any val\n"
      "class C is (M1 & M2)\n"
      "  new create() => None\n"
      "  fun @m(): None => None\n"
      "class D is (M1 & M2)\n"
      "  new create() => None\n"
      "  fun @m(): None => None\n"
      "primitive P\n"
      "  fun f(x: (I & M1 & M2)): Any val => g[(I & M1 & M2)](x)\n"
      "  fun \\noinline\\ g[X: I ref](x: X): Any val => x.m()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    // C's own method is C$m_o (void); C$m_o_v only exists on budget overflow.
    EXPECT_NE(mod->getFunction("C$m_o_v"), nullptr)
      << "Expected shared meet budget overflow to fall back to Any val";
  }

  // Element-wise tuple result narrowing when a sibling element is disjoint
  // across members: (U128, String) & (U128, U8) under checked
  // ((U128 | None), Any val) narrows element 0 to i128 while keeping element 1
  // as ptr in both member orders.
  for(const char* type : {"(I & T1 & T2)", "(I & T2 & T1)"})
  {
    SCOPED_TRACE(std::string("tuple result disjoint sibling ") + type);
    std::string x(type);
    std::string src =
      "trait T1\n"
      "  fun \\noalloc\\ @m(): (U128, String)\n"
      "\n"
      "trait T2\n"
      "  fun @m(): (U128, U8)\n"
      "\n"
      "interface I\n"
      "  fun @m(): ((U128 | None), Any val)\n"
      "\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + "): U128 => g[" + x + "](x)\n"
      "  fun \\noinline\\ g[X: I ref](x: X): U128 =>\n"
      "    match x.m()._1 | let n: U128 => n else 0 end\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let x: (" + x + " | None) = None\n"
      "    match x\n"
      "    | let v: " + x + " => P.f(v)\n"
      "    end";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_g");
    EXPECT_TRUE(has_indirect_call_returning_i128_ptr("P$box_g"))
      << "P.g indirect call did not return narrowed {i128, ptr} for " << type;
  }

  // Union-of-tuple member with concrete non-tuple, aliased wrong-arity tuple,
  // and aliased concrete union skips non-2-tuple arms and narrows element 0 to
  // U128; an abstract non-tuple arm (Empty) prevents narrowing.
  for(const char* union_arm : {
    "String",
    "Triple",
    "Other"})
  {
    for(const char* type : {"(I & T)", "(T & I)"})
    {
      SCOPED_TRACE(std::string("union-of-tuple ") + union_arm + " " + type);
      std::string x(type);
      std::string src =
        std::string("type Triple is (U8, U8, U8)\n"
        "type Other is (String | None)\n"
        "trait T\n"
        "  fun @m(a: ((U128, U64) | ") + union_arm + ")): U128\n"
        "\n"
        "interface I\n"
        "  fun @m(a: ((U128 | None), U64)): U128\n"
        "\n";

      for(const char* name : {"C", "D", "E", "F", "G"})
      {
        src += std::string("class ") + name + " is T\n"
          "  new create() => None\n"
          "  fun @m(a: (((U128 | None), U64) | " + union_arm + ")): U128 =>\n"
          "    match a | (let n: U128, let _: U64) => n else 0 end\n"
          "\n";
      }

      src +=
        "primitive P\n"
        "  fun f(x: " + x + ", a: (U128, U64)): U128 =>\n"
        "    g[" + x + "](x, a)\n"
        "  fun \\noinline\\ g[X: I ref](x: X, a: (U128, U64)): U128 => x.m(a)\n"
        "\n"
        "actor Main\n"
        "  new create(env: Env) =>\n";

      for(const char* name : {"C", "D", "E", "F", "G"})
        src += std::string("    P.f(") + name + ", (1, 2))\n";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      assert_defined_function("P$box_g");
      EXPECT_FALSE(runtime_function_is_called_from("pony_alloc_small",
        "P$box_g")) << "P.g unexpectedly boxed U128 element for " << type;
    }
  }

  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("union-of-tuple abstract arm ") + type);
    std::string x(type);
    std::string src =
      "interface val Empty\n"
      "trait T\n"
      "  fun @m(): ((U128, U64) | Empty)\n"
      "interface I\n"
      "  fun @m(): ((U128 | None), U64)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun @m(): (None, U64) => (None, 1)\n"
      "class D is T\n"
      "  new create() => None\n"
      "  fun @m(): (None, U64) => (None, 2)\n"
      "primitive P\n"
      "  fun f(x: " + x + "): U64 => g[" + x + "](x)\n"
      "  fun \\noinline\\ g[X: I ref](x: X): U64 => x.m()._2\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    EXPECT_EQ(mod->getFunction("C$m_2TQW_v"), nullptr)
      << "Empty arm was wrongly dropped to narrow element 0 to U128 for "
      << type;
    EXPECT_NE(mod->getFunction("C$m_2ToW_v"), nullptr)
      << "Expected checked C$m_2ToW_v for " << type;
  }

  // Union of intersections returning a tuple exercises element-wise tuple
  // joining across union arms in both member orders.
  for(const char* type : {"((I & T) | S)", "((T & I) | S)"})
  {
    SCOPED_TRACE(std::string("union tuple join ") + type);
    std::string x(type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(): (U128, U8)\n"
      "\n"
      "interface I\n"
      "  fun @m(): ((U128 | None), (U8 | None))\n"
      "\n"
      "trait S\n"
      "  fun \\noalloc\\ @m(): (U128, (U8 | None))\n"
      "\n";

    for(const char* name : {"C", "D", "E"})
    {
      src += std::string("class ") + name + " is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(): (U128, U8) => (1, 2)\n"
        "\n";
    }

    for(const char* name : {"F", "G"})
    {
      src += std::string("class ") + name + " is S\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(): (U128, (U8 | None)) =>\n"
        "    let v: U8 = 4\n"
        "    (3, v)\n"
        "\n";
    }

    src +=
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + "): U128 => g[" + x + "](x)\n"
      "  fun g[X: (I ref | S ref)](x: X): U128 =>\n"
      "    match x.m()._1 | let n: U128 => n else 0 end\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)\n"
      "    P.f(E)\n"
      "    P.f(F)\n"
      "    P.f(G)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    EXPECT_NE(mod->getFunction("C$m_2TQo_v"), nullptr)
      << "Tuple result was not joined element-wise to (U128, (U8 | None)) for "
      << type;
    EXPECT_EQ(mod->getFunction("F$m_2Too_v"), nullptr)
      << "Unexpected wider tuple wrapper F$m_2Too_v for " << type;
    check_small_number_in_object();
  }

  // Union of intersections checked against `Any val` where each arm narrows to
  // a matching-arity tuple joins element-wise to unboxed `(U128, (U8 | None))`.
  for(const char* type : {
    "((I & T1) | (I & T2))",
    "((T1 & I) | (T2 & I))"})
  {
    SCOPED_TRACE(std::string("union tuple join under Any val ") + type);
    std::string x(type);
    std::string src =
      "trait T1\n"
      "  fun @m(): (U128, U8)\n"
      "trait T2\n"
      "  fun @m(): (U128, None)\n"
      "interface I\n"
      "  fun @m(): Any val\n"
      "class C is T1\n"
      "  new create() => None\n"
      "  fun @m(): (U128, U8) => (1, 2)\n"
      "class D is T2\n"
      "  new create() => None\n"
      "  fun @m(): (U128, None) => (3, None)\n"
      "primitive P\n"
      "  fun f(x: " + x + "): Any val => g[" + x + "](x)\n"
      "  fun \\noinline\\ g[X: I ref](x: X): Any val => x.m()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    EXPECT_NE(mod->getFunction("C$m_2TQo_v"), nullptr)
      << "Tuple union under Any val was not joined element-wise for " << type;
  }

  // Type-alias parameter and result types unfold identically in both orders.
  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("typealias param & result ") + type);
    std::string x(type);
    std::string src =
      "type NumOpt is (U128 | None)\n"
      "type Num is U128\n"
      "\n"
      "trait T\n"
      "  fun \\noalloc\\ @m(a: Num): Num\n"
      "\n"
      "interface I\n"
      "  fun @m(a: NumOpt): NumOpt\n"
      "\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: NumOpt): Num =>\n"
        "    match a | let n: U128 => n else 0 end\n"
        "\n";
    }

    src +=
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", y: U128): U128 => g[" + x + "](x, y)\n"
      "  fun g[X: I ref](x: X, y: U128): U128 =>\n"
      "    match x.m(y) | let n: U128 => n else 0 end\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f(") + name + ", 1)\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Primitive and actor capability guards in parameter meets:
  // (U128 | None) & (U128 | Any ref) narrows to U128 because primitive None
  // cannot be trn^; (U128 | MyActor) & (U128 | Any val) narrows to U128
  // because actor MyActor cannot be val.
  for(const char* pair_def : {
    "trait M1\n  fun @m(a: (U128 | None)): U128\n"
    "trait M2\n  fun @m(a: (U128 | Any ref)): U128\n",
    "actor MyActor\n  new create() => None\n"
    "trait M1\n  fun @m(a: (U128 | MyActor)): U128\n"
    "trait M2\n  fun @m(a: (U128 | Any val)): U128\n"})
  {
    for(const char* type : {"(I & M1 & M2)", "(I & M2 & M1)"})
    {
      SCOPED_TRACE(std::string("primitive/actor cap guard ") + type);
      std::string x(type);
      std::string src = std::string(pair_def) +
        "interface I\n"
        "  fun @m(a: Any tag): U128\n"
        "\n";

      for(const char* name : {"C", "D", "E", "F", "G"})
      {
        src += std::string("class ") + name + " is (M1 & M2)\n"
          "  new create() => None\n"
          "  fun \\noalloc\\ @m(a: Any tag): U128 => 1\n"
          "\n";
      }

      src +=
        "primitive P\n"
        "  fun f(x: " + x + ", y: U128): U128 => g[" + x + "](x, y)\n"
        "  fun \\noinline\\ g[X: I ref](x: X, y: U128): U128 => x.m(y)\n"
        "\n"
        "actor Main\n"
        "  new create(env: Env) =>\n";

      for(const char* name : {"C", "D", "E", "F", "G"})
        src += std::string("    P.f(") + name + ", 1)\n";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
      assert_defined_function("P$box_g");
      EXPECT_FALSE(runtime_function_is_called_from("pony_alloc_small",
        "P$box_g")) << "P.g unexpectedly boxed U128 for " << type;
    }
  }

  // Direct call where one member takes a tuple with a non-val actor arm
  // `(U8, (U128 | MyActor))` and the other takes `Any val`: both `(I & T)`
  // (tuple checked) and `(T & I)` (`Any val` checked) narrow element 1 to U128.
  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("direct tuple vs Any val ") + type);
    std::string x(type);
    std::string src =
      "actor MyActor\n"
      "  new create() => None\n"
      "trait T\n"
      "  fun @m(a: Any val): U128\n"
      "interface I\n"
      "  fun @m(a: (U8, (U128 | MyActor))): U128\n"
      "\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: Any tag): U128 => 1\n"
        "\n";
    }

    src +=
      "primitive P\n"
      "  fun \\noinline\\ f(x: " + x + ", a: (U8, U128)): U128 => x.m(a)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f(") + name + ", (1, 2))\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_f");
    EXPECT_FALSE(runtime_function_is_called_from("pony_alloc_small",
      "P$box_f")) << "P.f unexpectedly boxed U128 element for " << type;
  }

  // Tuple-vs-non-tuple meet: (U128, Any box) & Any val narrows to
  // (U128, Any val) in both member orders.
  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("tuple vs Any val ") + type);
    std::string x(type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(a: (U128, Any box)): U128\n"
      "\n"
      "interface I\n"
      "  fun @m(a: Any val): U128\n"
      "\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: Any box): U128 => 1\n"
        "\n";
    }

    src +=
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", a: (U128, String)): U128 =>\n"
      "    g[" + x + "](x, a)\n"
      "  fun \\noinline\\ g[X: I ref](x: X, a: (U128, String)): U128 =>\n"
      "    x.m(a)\n"
      "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";

    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f(") + name + ", (1, \"ok\"))\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
    assert_defined_function("P$box_g");
    EXPECT_FALSE(runtime_function_is_called_from("pony_alloc_small",
      "P$box_g")) << "P.g unexpectedly boxed tuple for " << type;
  }
}

TEST_F(NoAllocLTOTest, NoAllocBareCallSoundnessGuards)
{
  // A tuple with a \nosupertype\ or struct-in-union element is not a subtype
  // of `Any val` or an empty interface `Empty`, yet still overlaps it on
  // `(None, U64)`. Must not drop `Any val`/`Empty` and narrow element 0 to
  // `U128`.
  for(const char* variant : {"nosup", "struct"})
  {
    for(const char* type : {"(I & T)", "(T & I)"})
    {
      SCOPED_TRACE(std::string("tuple top overlap ") + variant + " " + type);
      std::string x(type);
      std::string extra = (std::string(variant) == "nosup") ?
        "class \\nosupertype\\ val NoSup\n"
        "  new val create() => None\n"
        "interface I\n"
        "  fun @m(): ((U128 | None), (U64 | NoSup))\n"
        "trait T\n"
        "  fun @m(): ((U128, U64) | Any val)\n" :
        "struct S\n"
        "  var v: U8 = 0\n"
        "interface val Empty\n"
        "interface I\n"
        "  fun @m(): ((U128 | None), ((S, U8) | U64))\n"
        "trait T\n"
        "  fun @m(): ((U128, U64) | Empty)\n";
      std::string src =
        extra +
        "class C is T\n"
        "  new create() => None\n"
        "  fun @m(): ((U128 | None), U64) => (None, 1)\n"
        "class D is T\n"
        "  new create() => None\n"
        "  fun @m(): ((U128 | None), U64) => (None, 2)\n"
        "primitive P\n"
        "  fun f(x: " + x + "): (U128 | None) => g[" + x + "](x)\n"
        "  fun \\noinline\\ g[X: I ref](x: X): (U128 | None) => x.m()._1\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.f(C)\n"
        "    P.f(D)";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      auto mod = llvm::unwrap(compile->module);
      EXPECT_EQ(mod->getFunction("C$m_2TQo_v"), nullptr)
        << "Top arm was wrongly dropped to narrow element 0 to U128 for "
        << variant << " " << type;
      EXPECT_EQ(mod->getFunction("C$m_2TQW_v"), nullptr)
        << "Top arm was wrongly dropped to narrow to (U128, U64) for "
        << variant << " " << type;
      EXPECT_NE(mod->getFunction("C$m_2ToW_v"), nullptr)
        << "Expected pointer-element tuple method C$m_2ToW_v for "
        << variant << " " << type;
    }
  }

  // Meeting `(U128 | (None, (U64 | NoSup)))` with `(U128 | Any val)` under
  // `Any val` must preserve the `(None, U64)` overlap and not narrow to `U128`.
  for(const char* type : {"(I & T1 & T2)", "(I & T2 & T1)"})
  {
    SCOPED_TRACE(std::string("meet tuple top overlap ") + type);
    std::string x(type);
    std::string src =
      "class \\nosupertype\\ val NoSup\n"
      "  new val create() => None\n"
      "trait T1\n"
      "  fun @m(): (U128 | (None, (U64 | NoSup)))\n"
      "trait T2\n"
      "  fun @m(): (U128 | Any val)\n"
      "interface I\n"
      "  fun @m(): Any val\n"
      "class C is (T1 & T2)\n"
      "  new create() => None\n"
      "  fun @m(): (U128 | (None, U64)) => (None, 1)\n"
      "class D is (T1 & T2)\n"
      "  new create() => None\n"
      "  fun @m(): (U128 | (None, U64)) => (None, 2)\n"
      "primitive P\n"
      "  fun f(x: " + x + "): Any val => g[" + x + "](x)\n"
      "  fun \\noinline\\ g[X: I ref](x: X): Any val => x.m()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    EXPECT_EQ(mod->getFunction("C$m_Q_v"), nullptr)
      << "Tuple arm overlapping Any val was wrongly dropped to U128 for "
      << type;
    EXPECT_NE(mod->getFunction("C$m_o_v"), nullptr)
      << "Expected pointer-returning C$m_o_v for " << type;
  }

  // `(I & T[String iso^])` and `(I & T[String iso])` are different types.
  // Reaching `(I & T[String iso^])` first (via a direct local initialized from
  // `D[String iso^]`) must not select `iftype X! <: Any iso` (`U128`) for a
  // call on `(I & T[String iso])` holding `C[String iso]` (which returns None).
  for(const char* pair : {"(I & T[String iso])", "(T[String iso] & I)"})
  {
    std::string seed_pair = (pair[1] == 'I') ?
      "(I & T[String iso^])" : "(T[String iso^] & I)";
    SCOPED_TRACE(std::string("iso^ iftype seed ") + pair);
    std::string x(pair);
    std::string src =
      "trait T[X: #any*]\n"
      "  fun @m(): U128 iftype X! <: Any iso\n"
      "  fun @m(): (U128 | None)\n"
      "interface I\n"
      "  fun @m(): Any val\n"
      "class C[X] is T[X]\n"
      "  new create() => None\n"
      "  fun @m(): U128 iftype X! <: Any iso => 1\n"
      "  fun @m(): (U128 | None) => None\n"
      "class D[X: #any*] is T[X]\n"
      "  new create() => None\n"
      "  fun @m(): U128 iftype X! <: Any iso => 2\n"
      "  fun @m(): (U128 | None) => None\n"
      "primitive P\n"
      "  fun f(x: " + x + "): Any val => g[" + x + "](x)\n"
      "  fun \\noinline\\ g[X: I ref](x: X): Any val => x.m()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C[String iso])\n"
      "    P.f(D[String iso])\n"
      "    let seed: " + seed_pair + " = D[String iso^]";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_g");
    EXPECT_TRUE(has_indirect_call_returning_ptr("P$box_g"))
      << "Expected pointer-returning indirect call in P.g for " << pair;
    EXPECT_FALSE(has_indirect_call_returning_i128("P$box_g"))
      << "iso^ seed poisoned iftype narrowing to i128 for " << pair;
  }

  // An `iso^` seed with a `\noalloc\` specialization must not mark
  // a non-`\noalloc\` call forwarding method on `C[String iso]` as `\noalloc\`.
  // `T`/`C`/`D` take `(U8, Any val)` while `I` takes `(U8, String)` — same
  // storage mangle (`2TCo`) on both 32-bit and 64-bit, but distinct mangled
  // names, so `C` has a forwarding wrapper.
  for(const char* pair : {"(I & T[String iso])", "(T[String iso] & I)"})
  {
    std::string seed_pair = (pair[1] == 'I') ?
      "(I & T[String iso^])" : "(T[String iso^] & I)";
    SCOPED_TRACE(std::string("iso^ noalloc seed ") + pair);
    std::string x(pair);
    std::string src =
      "primitive Ok\n"
      "class val Boxed\n"
      "  let n: U64 = 1\n"
      "  new val create() => None\n"
      "trait T[X: #any*]\n"
      "  fun \\noalloc\\ @m(a: (U8, Any val)): Any val iftype X! <: Any iso\n"
      "  fun @m(a: (U8, Any val)): Any val\n"
      "interface I\n"
      "  fun @m(a: (U8, String)): Any val\n"
      "class C[X] is T[X]\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U8, Any val)): Any val\n"
      "    iftype X! <: Any iso => Ok\n"
      "  fun @m(a: (U8, Any val)): Any val => Boxed\n"
      "class D[X: #any*] is T[X]\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U8, Any val)): Any val\n"
      "    iftype X! <: Any iso => Ok\n"
      "  fun @m(a: (U8, Any val)): Any val => Ok\n"
      "primitive P\n"
      "  fun f(x: " + x + "): Any val => g[" + x + "](x)\n"
      "  fun \\noinline\\ g[X: I ref](x: X): Any val => x.m((1, \"ok\"))\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C[String iso])\n"
      "    P.f(D[String iso])\n"
      "    let seed: " + seed_pair + " = D[String iso^]";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Method-typearg ephemerality: `Wrap[String iso^]` satisfies `HasIso`
  // (`get(): String iso`) and `Wrap[String iso]` does not
  // (`get(): String tag`). Seeding `x.m[Wrap[String iso^]]()` before calling
  // `x.m[Wrap[String iso]]()` must not narrow the second method via
  // `iftype Z <: HasIso`.
  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("method typearg iso^ seed ") + type);
    std::string x(type);
    std::string src =
      "interface HasIso\n"
      "  fun get(): String iso\n"
      "interface Wrap[X: #any*]\n"
      "  fun get(): X!\n"
      "trait T\n"
      "  fun @m[Z](): U128 iftype Z <: HasIso\n"
      "  fun @m[Z](): (U128 | None)\n"
      "interface I\n"
      "  fun @m[Z](): Any val\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun @m[Z](): U128 iftype Z <: HasIso => 1\n"
      "  fun @m[Z](): (U128 | None) => None\n"
      "class D is T\n"
      "  new create() => None\n"
      "  fun @m[Z](): U128 iftype Z <: HasIso => 2\n"
      "  fun @m[Z](): (U128 | None) => None\n"
      "primitive P\n"
      "  fun seed(x: " + x + "): Any val => g_eph[" + x + "](x)\n"
      "  fun g_eph[X: I ref](x: X): Any val => x.m[Wrap[String iso^]]()\n"
      "  fun f(x: " + x + "): Any val => g[" + x + "](x)\n"
      "  fun \\noinline\\ g[X: I ref](x: X): Any val =>\n"
      "    x.m[Wrap[String iso]]()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.seed(D)\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_g");
    EXPECT_TRUE(has_indirect_call_returning_ptr("P$box_g__"))
      << "Expected pointer-returning indirect call in P.g for " << type;
    EXPECT_FALSE(has_indirect_call_returning_i128("P$box_g__"))
      << "Method typearg iso^ seed poisoned narrowing to i128 for " << type;
  }

  // Method-typearg ephemerality: seeding
  // `x.m[Wrap[String iso^]]((1, "ok"))` on `(I & T)` while `C`'s own method is
  // reached with `Wrap[String iso]` (allocating `Boxed`) must not falsely mark
  // `C`'s forwarding method as `\noalloc\`.
  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("method typearg iso^ noalloc seed ") + type);
    std::string x(type);
    std::string src =
      "primitive Ok\n"
      "class val Boxed\n"
      "  let n: U64 = 1\n"
      "  new val create() => None\n"
      "interface HasIso\n"
      "  fun get(): String iso\n"
      "interface Wrap[X: #any*]\n"
      "  fun get(): X!\n"
      "trait T\n"
      "  fun \\noalloc\\ @m[Z](a: (U8, Any val)): Any val iftype Z <: HasIso\n"
      "  fun @m[Z](a: (U8, Any val)): Any val\n"
      "interface I\n"
      "  fun @m[Z](a: (U8, String)): Any val\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m[Z](a: (U8, Any val)): Any val\n"
      "    iftype Z <: HasIso => Ok\n"
      "  fun @m[Z](a: (U8, Any val)): Any val => Boxed\n"
      "class D is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m[Z](a: (U8, Any val)): Any val\n"
      "    iftype Z <: HasIso => Ok\n"
      "  fun @m[Z](a: (U8, Any val)): Any val => Ok\n"
      "primitive P\n"
      "  fun seed(x: " + x + "): Any val => g_eph[" + x + "](x)\n"
      "  fun g_eph[X: I ref](x: X): Any val =>\n"
      "    x.m[Wrap[String iso^]]((1, \"ok\"))\n"
      "  fun f(x: " + x + "): Any val => g[" + x + "](x)\n"
      "  fun \\noinline\\ g[X: I ref](x: X): Any val =>\n"
      "    x.m[Wrap[String iso]]((1, \"ok\"))\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.seed(D)\n"
      "    P.f(C)\n"
      "    P.f(D)\n"
      "    C.m[Wrap[String iso]]((1, \"ok\"))";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // A `\noalloc\` `TK_METHODGROUP` default with a narrower `iftype`
  // specialization for an iso (`U128` vs `(U128 | Ok)`) must not mark a
  // boxing forwarding wrapper `\noalloc\` on a union or bare intersection.
  {
    SCOPED_TRACE("ephemeral methodgroup default narrowing union");
    const char* src =
      "primitive Ok\n"
      "trait T[A]\n"
      "  fun \\noalloc\\ m(a: U128): (U128 | Ok) => Ok\n"
      "  fun \\noalloc\\ m(a: U128): U128 iftype A <: String iso => a\n"
      "class C[A] is T[A]\n"
      "  new create() => None\n"
      "primitive Other\n"
      "  fun \\noalloc\\ m(a: U128): (U128 | Ok) => Ok\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let x: (T[String iso] | Other) =\n"
      "      if true then C[String iso] else Other end\n"
      "    x.m(1)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* pair : {"(I & T[String iso])", "(T[String iso] & I)"})
  {
    SCOPED_TRACE(std::string("ephemeral methodgroup default narrowing bare ") +
      pair);
    std::string x(pair);
    std::string src =
      "primitive Ok\n"
      "trait T[A]\n"
      "  fun \\noalloc\\ @m(a: U128): (U128 | Ok) => Ok\n"
      "  fun \\noalloc\\ @m(a: U128): U128 iftype A <: String iso => a\n"
      "interface I\n"
      "  fun @m(a: U128): (U128 | Ok)\n"
      "class C[A] is T[A]\n"
      "  new create() => None\n"
      "class D[A] is T[A]\n"
      "  new create() => None\n"
      "primitive P\n"
      "  fun f(x: " + x + "): (U128 | Ok) => g[" + x + "](x)\n"
      "  fun \\noinline\\ g[X: I ref](x: X): (U128 | Ok) => x.m(1)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C[String iso])\n"
      "    P.f(D[String iso])";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Constrained `\noalloc\` default method (`Z: HasIso`): `Wrap[String iso^]`
  // meets the constraint and `Wrap[String iso]` doesn't. So seeding
  // `Wrap[String iso^]` must not mark `C`'s allocating `Wrap[String iso]`
  // forwarding wrapper `\noalloc\`.
  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("constrained noalloc default ephem ") + type);
    std::string x(type);
    std::string src =
      "primitive Ok\n"
      "class val Boxed\n"
      "  let n: U64 = 1\n"
      "  new val create() => None\n"
      "interface HasIso\n"
      "  fun get(): String iso\n"
      "interface Wrap[X: #any*]\n"
      "  fun get(): X!\n"
      "trait T\n"
      "  fun \\noalloc\\ @m[Z: HasIso](a: (U8, Any val)): Any val\n"
      "interface I\n"
      "  fun @m[Z: Any #any](a: (U8, String)): Any val\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m[Z: Any #any](a: (U8, Any val)): Any val\n"
      "    iftype Z <: HasIso => Ok\n"
      "  fun @m[Z: Any #any](a: (U8, Any val)): Any val => Boxed\n"
      "class D is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m[Z: Any #any](a: (U8, Any val)): Any val => Ok\n"
      "primitive P\n"
      "  fun seed(x: " + x + "): Any val => g_eph[" + x + "](x)\n"
      "  fun g_eph[X: I ref](x: X): Any val =>\n"
      "    x.m[Wrap[String iso^]]((1, \"ok\"))\n"
      "  fun f(x: " + x + "): Any val => g[" + x + "](x)\n"
      "  fun \\noinline\\ g[X: I ref](x: X): Any val =>\n"
      "    x.m[Wrap[String iso]]((1, \"ok\"))\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.seed(D)\n"
      "    P.f(C)\n"
      "    P.f(D)\n"
      "    C.m[Wrap[String iso]]((1, \"ok\"))";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // A U128 is an `Iface[String iso]`, so `(U128 | U64)` keeps both members when
  // it meets `(Iface[String iso] | U64)`. A U128 isn't an `Iface[String iso^]`,
  // whose guard holds, so only the U64 is left there.
  for(const char* arg : {"String iso", "String iso^"})
  {
    for(const char* pair : {"(T1 & T2)", "(T2 & T1)"})
    {
      SCOPED_TRACE(std::string("machine word vs iftype interface ") + arg +
        " " + pair);
      std::string x(pair);
      std::string src =
        "interface val Iface[X: #any*]\n"
        "  fun box eq(y: U128): U8 iftype X! <: Any iso\n"
        "  fun box eq(y: U128): (Bool | U8)\n"
        "trait T1\n"
        "  fun @m(): (U128 | U64)\n"
        "trait T2\n"
        "  fun @m(): (Iface[" + std::string(arg) + "] | U64)\n"
        "class C is (T1 & T2)\n"
        "  new create() => None\n"
        "  fun @m(): U64 => 1\n"
        "class D is (T1 & T2)\n"
        "  new create() => None\n"
        "  fun @m(): U64 => 2\n"
        "primitive P\n"
        "  fun f(x: " + x + "): (U128 | U64) => g[" + x + "](x)\n"
        "  fun \\noinline\\ g[X: T1 ref](x: X): (U128 | U64) => x.m()\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.f(C)\n"
        "    P.f(D)";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      assert_defined_function("P$box_g");

      if(std::string(arg) == "String iso")
      {
        EXPECT_TRUE(has_indirect_call_returning_ptr("P$box_g"));
      } else {
        EXPECT_FALSE(has_indirect_call_returning_ptr("P$box_g"));
        EXPECT_TRUE(has_indirect_call_matching("P$box_g",
          [](llvm::Type* ty) { return ty->isIntegerTy(64); }));
      }
    }
  }

  // In a program that also has a `T[String iso^]`, a default method that
  // returns `Box[A!]` (no `iftype` guard) must not make ponyc narrow
  // `(U32, Any val)` to `(U32, Box[String iso] val)` for a `T[String iso]`
  // receiver returning `(U32, Box[String tag] val)`.
  for(const char* pair : {"(U & T[String iso])", "(T[String iso] & U)"})
  {
    std::string seed_pair = (pair[1] == 'U') ?
      "(U & T[String iso^])" : "(T[String iso^] & U)";
    SCOPED_TRACE(std::string("iso^ default A! signature drift ") + pair);
    std::string x(pair);
    std::string src =
      "class Box[X]\n"
      "  new val create() => None\n"
      "trait U\n"
      "  fun @m(): (U32, Any val)\n"
      "trait T[A: #any*]\n"
      "  fun @m(): (U32, (Box[A!] val | None))\n"
      "class SeedImpl is (U & T[String iso^])\n"
      "  new create() => None\n"
      "  fun @m(): (U32, None) => (1, None)\n"
      "class Impl is (U & T[String iso])\n"
      "  new create() => None\n"
      "  fun @m(): (U32, Box[String tag] val) => (1, Box[String tag])\n"
      "class Impl2 is (U & T[String iso])\n"
      "  new create() => None\n"
      "  fun @m(): (U32, Box[String tag] val) => (2, Box[String tag])\n"
      "primitive P\n"
      "  fun \\noinline\\ call[X: U ref](x: X): Bool =>\n"
      "    match x.m()\n"
      "    | (_, let _: Box[String iso] val) => false\n"
      "    | (_, let _: Box[String tag] val) => true\n"
      "    else false\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.call[" + x + "](Impl)\n"
      "    P.call[" + x + "](Impl2)\n"
      "    let seed: " + seed_pair + " = SeedImpl";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_call");
    EXPECT_TRUE(has_indirect_call_matching("P$box_call",
      [](llvm::Type*) { return true; }))
      << "Expected indirect call in P.call for " << pair;
    EXPECT_FALSE(has_indirect_call_matching("P$box_call",
      [](llvm::Type* ty) {
        auto *st = llvm::dyn_cast<llvm::StructType>(ty);
        return (st != nullptr) && st->hasName() &&
          st->getName().contains("Box_String_iso_");
      }))
      << "Call wrongly narrowed to Box[String iso] for "
      << pair;
  }

  // Non-bare union-of-intersection with uninhabited `(struct, U128)` vs
  // `Any val` arm must still skip the uninhabited arm in `union_callable` and
  // keep unboxed U128.
  {
    SCOPED_TRACE("non-bare uninhabited struct tuple");
    const char* src =
      "struct S\n"
      "  var x: U32 = 0\n"
      "interface Super\n"
      "  fun m(x: U128): Any val\n"
      "trait A\n"
      "  fun \\noalloc\\ m(x: (U128 | None)): (S, U128)\n"
      "interface B\n"
      "  fun m(x: (U128 | None)): Any val\n"
      "class C\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(x: U128): U128 => x\n"
      "class D\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(x: U128): U128 => x\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(u: ((A & B) | C | D), y: U128): U128 =>\n"
      "    g[((A & B) | C | D)](u, y)\n"
      "  fun \\noinline\\ g[X: Super ref](u: X, y: U128): U128 =>\n"
      "    match u.m(y) | let n: U128 => n else 0 end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C, 1)\n"
      "    P.f(D, 2)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    EXPECT_EQ(mod->getFunction("C$box_m_Qo"), nullptr);
    EXPECT_EQ(mod->getFunction("C$ref_m_Qo"), nullptr);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // `method_with_types` must not refine `existing->combined_result` or call
  // `add_type` after `reach_finish` (`r->finished`), or a new `reach_type_t`
  // with `c_type == NULL` crashes `finish_call_result`.
  {
    SCOPED_TRACE("codegen-time method_with_types refinement guard");
    const char* src =
      "class Box[X: #any*]\n"
      "  new val create() => None\n"
      "primitive A1\n"
      "primitive A2\n"
      "primitive B\n"
      "primitive C\n"
      "primitive D\n"
      "interface I1\n"
      "  fun @m(): (Box[String iso] val | A1 | A2 | B)\n"
      "interface I2\n"
      "  fun @m(): (Box[String iso^] val | A1 | A2 | C)\n"
      "interface I3\n"
      "  fun @m(): (A1 | A2 | B | C | D)\n"
      "class Impl\n"
      "  new create() => None\n"
      "  fun @m(): A1 => A1\n"
      "class Impl2\n"
      "  new create() => None\n"
      "  fun @m(): A2 => A2\n"
      "primitive P\n"
      "  fun \\noinline\\ f1[Y: I1 ref](y: Y): Any val => y.m()\n"
      "  fun \\noinline\\ f2[Y: I2 ref](y: Y): Any val => y.m()\n"
      "  fun \\noinline\\ f3[Y: I3 ref](y: Y): Any val => y.m()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f1[(I1 & I2 & I3)](Impl)\n"
      "    P.f1[(I1 & I2 & I3)](Impl2)\n"
      "    P.f2[(I1 & I2 & I3)](Impl)\n"
      "    P.f3[(I1 & I2 & I3)](Impl)";

    opt.release = true;
    TEST_COMPILE(src);
    assert_defined_function("P$box_f2");
  }

  // Exponential tuple-alias DAGs and wide intersections must hit
  // `TYPE_WALK_BUDGET` and fall back to checked types cleanly.
  {
    SCOPED_TRACE("tuple alias DAG budget");
    const char* src =
      "type T0 is U128\n"
      "type T1 is (T0, T0, T0, T0)\n"
      "type T2 is (T1, T1, T1, T1)\n"
      "type T3 is (T2, T2, T2, T2)\n"
      "type T4 is (T3, T3, T3, T3)\n"
      "interface I1\n"
      "  fun @f(): (Any val, Any val, Any val, Any val)\n"
      "interface I2\n"
      "  fun @f(): T4\n"
      "primitive P\n"
      "  fun \\noinline\\ g[X: I1 ref](x: X): Any val => x.f()._1\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let x: ((I1 & I2) | None) = None\n"
      "    match x | let y: (I1 & I2) => P.g[(I1 & I2)](y) end";

    opt.release = true;
    TEST_COMPILE(src);
    assert_defined_function("P$box_g");
    bool checked_4ptr = has_indirect_call_matching("P$box_g",
      [](llvm::Type* ty) {
        auto *st = llvm::dyn_cast<llvm::StructType>(ty);
        return (st != nullptr) && (st->getNumElements() == 4) &&
          st->getElementType(0)->isPointerTy() &&
          st->getElementType(1)->isPointerTy() &&
          st->getElementType(2)->isPointerTy() &&
          st->getElementType(3)->isPointerTy();
      });
    EXPECT_TRUE(checked_4ptr)
      << "Expected T4 to hit TYPE_WALK_BUDGET and keep 4-ptr checked tuple";
  }

  {
    SCOPED_TRACE("intersection alias DAG");
    const char* src =
      "interface I1\n"
      "  fun @f(x: (U128 | None)): (U128 | None)\n"
      "interface I2\n"
      "  fun @f(x: U128): U128\n"
      "class C\n"
      "  new create() => None\n"
      "  fun @f(x: (U128 | None)): U128 => 1\n"
      "class D\n"
      "  new create() => None\n"
      "  fun @f(x: (U128 | None)): U128 => 2\n"
      "type D0 is (I1 & I2)\n"
      "type D1 is (D0 & D0 & D0 & D0)\n"
      "type D2 is (D1 & D1 & D1 & D1)\n"
      "type D3 is (D2 & D2 & D2 & D2)\n"
      "type D4 is (D3 & D3)\n"
      "primitive P\n"
      "  fun \\noinline\\ g[X: I1 ref](x: X): (U128 | None) => x.f(1)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.g[D4](C)\n"
      "    P.g[D4](D)";

    opt.release = true;
    TEST_COMPILE(src);
    assert_defined_function("P$box_g");
    EXPECT_TRUE(has_indirect_call_returning_i128("P$box_g"))
      << "Expected D4 to have the members of D0";
  }

  {
    SCOPED_TRACE("wide intersection budget");
    std::string wide = "(I1 & I2";

    for(int i = 0; i < 129; i++)
      wide += " & I1 & I2";

    std::string src =
      "interface I1\n"
      "  fun @f(x: (U128 | None)): (U128 | None)\n"
      "interface I2\n"
      "  fun @f(x: U128): U128\n"
      "class C\n"
      "  new create() => None\n"
      "  fun @f(x: (U128 | None)): U128 => 1\n"
      "class D\n"
      "  new create() => None\n"
      "  fun @f(x: (U128 | None)): U128 => 2\n"
      "type D0 is " + wide + ")\n"
      "primitive P\n"
      "  fun \\noinline\\ g[X: I1 ref](x: X): (U128 | None) => x.f(1)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.g[D0](C)\n"
      "    P.g[D0](D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_g");
    EXPECT_TRUE(has_indirect_call_returning_ptr("P$box_g"))
      << "Expected D0 to hit TYPE_WALK_BUDGET and keep checked ptr ABI";
  }
}

TEST_F(NoAllocLTOTest, NoAllocBareCallAdditionalNarrowingPaths)
{
  // Direct bare call with correlated union-of-tuples vs tuple-of-union narrows
  // to `(U128, String)` (`{i128, ptr}`) in both `(T & I)` and `(I & T)`.
  for(const char* type : {"(T & I)", "(I & T)"})
  {
    SCOPED_TRACE(std::string("direct correlated tuple union ") + type);
    std::string x(type);
    std::string src =
      "trait T\n"
      "  fun @m(): ((U128, String) | (None, U64))\n"
      "interface I\n"
      "  fun @m(): ((U128 | None), String)\n";
    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is T\n"
        "  new create() => None\n"
        "  fun @m(): (U128, String) => (1, \"ok\")\n";
    }
    src +=
      "primitive P\n"
      "  fun \\noinline\\ f(x: " + x + "): U128 =>\n"
      "    match x.m() | (let n: U128, let _: String) => n end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";
    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f(") + name + ")\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_f");
    EXPECT_TRUE(has_indirect_call_returning_i128_ptr("P$box_f"))
      << "P.f indirect call did not return narrowed {i128, ptr} for " << type;
  }

  // Union member with multiple matching-arity tuple arms narrows common
  // element 0 to U128 (`{i128, ptr}`) while joining element 1 to (U64 |
  // String).
  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("multi-arm tuple union ") + type);
    std::string x(type);
    std::string src =
      "trait T\n"
      "  fun @m(): ((U128, U64) | (U128, String))\n"
      "interface I\n"
      "  fun @m(): ((U128 | None), Any val)\n";
    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is T\n"
        "  new create() => None\n"
        "  fun @m(): (U128, String) => (1, \"ok\")\n";
    }
    src +=
      "primitive P\n"
      "  fun f(x: " + x + "): U128 => g[" + x + "](x)\n"
      "  fun \\noinline\\ g[X: I ref](x: X): U128 =>\n"
      "    match x.m()._1 | let n: U128 => n else 0 end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";
    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f(") + name + ")\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_g");
    EXPECT_TRUE(has_indirect_call_returning_i128_ptr("P$box_g"))
      << "P.g indirect call did not return narrowed {i128, ptr} for " << type;
  }

  // Intersection member lacking `@m`, mismatched method typearg count,
  // method typeparam substitution (`Z = U128`), and multi-call anchor cache
  // reuse across distinct argument types (`U128` and `None`).
  for(const char* type : {"(Marker & I & T)", "(I & T & Marker)"})
  {
    SCOPED_TRACE(std::string("member without method ") + type);
    std::string x(type);
    std::string src =
      "trait Marker\n"
      "  fun tag mark(): U8 => 1\n"
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128): U128\n"
      "interface I\n"
      "  fun @m(a: (U128 | None)): (U128 | None)\n";
    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is (Marker & T)\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None)): U128 =>\n"
        "    match a | let n: U128 => n else 0 end\n";
    }
    src +=
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", y: U128): U128 =>\n"
      "    g[" + x + "](x, y)\n"
      "  fun \\noinline\\ g[X: I ref](x: X, y: U128): U128 =>\n"
      "    match x.m(y) | let n: U128 => n else 0 end\n"
      "  fun h[X: I ref](x: X): (U128 | None) => x.m(None)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";
    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f(") + name + ", 1)\n    P.h[" + x + "](" +
        name + ")\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
    assert_defined_function("P$box_g");
    EXPECT_FALSE(runtime_function_is_called_from("pony_alloc_small", "P$box_g"))
      << "P.g unexpectedly boxed U128 for " << type;
    auto mod = llvm::unwrap(compile->module);
    EXPECT_NE(mod->getFunction("C$m_QQ_v"), nullptr);
    EXPECT_NE(mod->getFunction("C$m_oQ_v"), nullptr);
  }

  for(const char* type : {"(T1 & I & T2)", "(I & T1 & T2)"})
  {
    SCOPED_TRACE(std::string("mismatched typearg count ") + type);
    std::string x(type);
    std::string src =
      "interface T1\n"
      "  fun @m[Z: Any val](a: Z): Z\n"
      "trait T2\n"
      "  fun \\noalloc\\ @m(a: U128): U128\n"
      "interface I\n"
      "  fun @m(a: (U128 | None)): (U128 | None)\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", y: U128): U128 =>\n"
      "    g[" + x + "](x, y)\n"
      "  fun \\noinline\\ g[X: I ref](x: X, y: U128): U128 =>\n"
      "    match x.m(y) | let n: U128 => n else 0 end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let x: (" + x + " | None) = None\n"
      "    match x | let v: " + x + " => P.f(v, 1) end";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_g");
    EXPECT_TRUE(has_indirect_call_returning_i128("P$box_g"))
      << "P.g did not narrow indirect call result to i128 for " << type;
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("method typeparam substitution ") + type);
    std::string x(type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m[Z: Any val](a: Z, d: Z): Z\n"
      "interface I\n"
      "  fun @m[Z: Any val](a: (Z | None), d: Z): (Z | None)\n";
    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m[Z: Any val](a: (Z | None), d: Z): Z =>\n"
        "    match a | let z: Z => z else d end\n";
    }
    src +=
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", y: U128): U128 =>\n"
      "    g[" + x + "](x, y)\n"
      "  fun \\noinline\\ g[X: I ref](x: X, y: U128): U128 =>\n"
      "    match x.m[U128](y, 0) | let n: U128 => n else 0 end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";
    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f(") + name + ", 1)\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_g");
    EXPECT_TRUE(has_indirect_call_returning_i128("P$box_g"))
      << "P.g did not narrow indirect call result to i128 for " << type;
    EXPECT_FALSE(runtime_function_is_called_from("pony_alloc_small", "P$box_g"))
      << "P.g unexpectedly boxed U128 for " << type;
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Tuple result r_mangled collision: reaching `addressof x.m`, whose result
  // is `(U128, (One & Two))`, before a `\noalloc\` match on generic
  // `R = (U128, One)` must leave the narrowed result for `finish_call_result`,
  // so the match does not box. `R` can be any type, so the pattern is `tag`.
  for(const char* type : {"(T[(U128, One)] & I)", "(I[(U128, One)] & T)"})
  {
    SCOPED_TRACE(std::string("tuple result combined_result collision ") + type);
    bool t_first = (type[1] == 'T');
    std::string x(type);
    std::string decls = t_first ?
      "trait T[R]\n"
      "  fun \\noalloc\\ @m(): R\n"
      "interface I\n"
      "  fun @m(): (U128, Two)\n" :
      "trait T\n"
      "  fun \\noalloc\\ @m(): (U128, Two)\n"
      "interface I[R]\n"
      "  fun @m(): R\n";
    std::string impl = t_first ? "T[(U128, One)]" : "T";
    std::string wide_bound = t_first ? "T[R] ref" : "I[R] ref";
    std::string src =
      "use @ext[None](fn: @{(): (U128, (One & Two))})\n"
      "interface val One\n"
      "  fun one(): U8\n"
      "interface val Two\n"
      "  fun two(): U8\n"
      "primitive Both\n"
      "  fun one(): U8 => 1\n"
      "  fun two(): U8 => 2\n" +
      decls;
    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is " + impl + "\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(): (U128, Both) => (1, Both)\n";
    }
    src +=
      "primitive P\n"
      "  fun first_addr(x: " + x + ") => @ext(addressof x.m)\n"
      "  fun \\noalloc\\ second(x: " + x + "): U128 =>\n"
      "    gi[(U128, One), " + x + "](x)\n"
      "  fun \\noinline\\ gi[R, X: " + wide_bound + "](x: X): U128 =>\n"
      "    match x.m()\n"
      "    | let _: ((U128 tag, Two tag) | None tag) => 1 else 0 end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";
    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("    P.first_addr(") + name + ")\n"
        "    P.second(" + name + ")\n";
    }

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_gi");
    EXPECT_FALSE(runtime_function_is_called_from("pony_alloc_small",
      "P$box_gi")) << "P.gi unexpectedly boxed tuple for " << type;
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Refining `existing->combined_result` on `r_mangled` collision to a new
  // synthesized meet type `(U8, (One & Two))` must reach the refined type so
  // dynamic matching (`gen_box`) finds it in `reach`. Many has 256 members,
  // which is too many for the walk that narrows a call's types. So `f1` and
  // `f2` collide on `m_2TCo_v`. The members are traits because a subtype check
  // of a trait takes much less time than one of an interface.
  std::string many = "type Many is (Named0";

  for(int i = 1; i < 256; i++)
    many += " & Named" + std::to_string(i);

  many += ")\n";

  for(int i = 0; i < 256; i++)
    many += "trait Named" + std::to_string(i) + "\n";

  for(const char* type : {"(T1 & T2[(U8, Two)] & Many)",
    "(T2[(U8, Two)] & T1 & Many)"})
  {
    SCOPED_TRACE(std::string("refined combined_result gen_box ") + type);
    std::string x(type);
    std::string src = many +
      "interface val One\n"
      "  fun one(): U8\n"
      "interface val Two\n"
      "  fun two(): U8\n"
      "class val Both is (One & Two)\n"
      "  new val create() => None\n"
      "  fun one(): U8 => 1\n"
      "  fun two(): U8 => 2\n"
      "interface T1\n"
      "  fun @m(): (U8, One)\n"
      "interface T2[R]\n"
      "  fun @m(): R\n"
      "class C is Many\n"
      "  new create() => None\n"
      "  fun @m(): (U8, Both) => (1, Both)\n"
      "primitive P\n"
      "  fun f1[X: T1 ref](x: X): (U8, One) => x.m()\n"
      "  fun f2[R, X: T2[R] ref](x: X): U8 =>\n"
      "    match x.m()\n"
      "    | let p: ((U8 tag, Both tag) | None tag) => 1\n"
      "    else\n"
      "      0\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f1[" + x + "](C)\n"
      "    P.f2[(U8, Two), " + x + "](C)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    bool found_refined_tuple = false;
    for(auto *st : llvm::unwrap(compile->module)->getIdentifiedStructTypes())
    {
      if(st->hasName() && st->getName().contains("U8_val") &&
        st->getName().contains("One_val") && st->getName().contains("Two_val"))
      {
        found_refined_tuple = true;
        break;
      }
    }
    EXPECT_TRUE(found_refined_tuple)
      << "Expected refined (U8, (One & Two)) tuple type in module for " << type;
  }

  // The same for calls that omit an argument, whichever call reach finds first.
  // The method for such a call has a result type of its own.
  for(const char* calls : {
    "    P.f1[Members](C)\n    P.f2[(U8, Two), Members](C)",
    "    P.f2[(U8, Two), Members](C)\n    P.f1[Members](C)"})
  {
    SCOPED_TRACE(std::string("refined result, omitted argument ") + calls);
    std::string src = many +
      "interface val One\n"
      "  fun one(): U8\n"
      "interface val Two\n"
      "  fun two(): U8\n"
      "class val Both is (One & Two)\n"
      "  new val create() => None\n"
      "  fun one(): U8 => 1\n"
      "  fun two(): U8 => 2\n"
      "interface T1\n"
      "  fun @m(x: U8 = 1): (U8, One)\n"
      "interface T2[R]\n"
      "  fun @m(x: U8 = 2): R\n"
      "type Members is (T1 & T2[(U8, Two)] & Many)\n"
      "class C is Many\n"
      "  new create() => None\n"
      "  fun @m(x: U8 = 3): (U8, Both) => (x, Both)\n"
      "primitive P\n"
      "  fun f1[X: T1 ref](x: X): (U8, One) => x.m()\n"
      "  fun f2[R, X: T2[R] ref](x: X): U8 =>\n"
      "    match x.m()\n"
      "    | let p: ((U8 tag, Both tag) | None tag) => 1\n"
      "    else\n"
      "      0\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + std::string(calls);

    opt.release = true;
    TEST_COMPILE(src.c_str());
    bool found_refined_tuple = false;

    for(auto *st : llvm::unwrap(compile->module)->getIdentifiedStructTypes())
    {
      if(st->hasName() && st->getName().contains("U8_val") &&
        st->getName().contains("One_val") && st->getName().contains("Two_val"))
        found_refined_tuple = true;
    }

    EXPECT_TRUE(found_refined_tuple);
  }

  // `r_mangled` collision ABI guards: when colliding `m_o_v` calls meet to a
  // different storage representation (`(U64 | None)` & `(U64 | String)` ->
  // `U64`) or flip bare-void ABI (`(U64 | None)` & `(String | None)` ->
  // `None`), `existing->result` must retain its pointer ABI.
  for(const char* second_ret : {"(U64 | String)", "(String | None)"})
  {
    SCOPED_TRACE(std::string("collision ABI guard ") + second_ret);
    std::string r2(second_ret);
    std::string impl_ret = (r2 == "(U64 | String)") ? "U64" : "None";
    std::string impl_body = (r2 == "(U64 | String)") ? "1" : "None";
    std::string src = many +
      "interface T1\n"
      "  fun @m(): (U64 | None)\n"
      "interface T2[R]\n"
      "  fun @m(): R\n"
      "class C is Many\n"
      "  new create() => None\n"
      "  fun @m(): " + impl_ret + " => " + impl_body + "\n"
      "class D is Many\n"
      "  new create() => None\n"
      "  fun @m(): " + impl_ret + " => " + impl_body + "\n"
      "primitive P\n"
      "  fun \\noinline\\ f1[X: T1 ref](x: X): (U64 | None) =>\n"
      "    x.m()\n"
      "  fun \\noinline\\ f2[R, X: T2[R] ref](x: X): R =>\n"
      "    x.m()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f1[(T1 & T2[" + r2 + "] & Many)](C)\n"
      "    P.f1[(T1 & T2[" + r2 + "] & Many)](D)\n"
      "    P.f2[" + r2 + ", (T1 & T2[" + r2 + "] & Many)](C)\n"
      "    P.f2[" + r2 + ", (T1 & T2[" + r2 + "] & Many)](D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_f1");
    assert_defined_function("P$box_f2");
    EXPECT_TRUE(has_indirect_call_returning_ptr("P$box_f1"))
      << "Collision refinement corrupted P.f1 pointer call ABI for " << r2;
    EXPECT_TRUE(has_indirect_call_returning_ptr("P$box_f2"))
      << "Collision refinement corrupted P.f2 pointer call ABI for " << r2;
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$m_o_v");
    ASSERT_NE(fn, nullptr);
    EXPECT_TRUE(fn->getReturnType()->isPointerTy())
      << "Collision refinement corrupted pointer return ABI for " << r2;
  }

  // Non-bare union and bare intersection `\noalloc\` generic methods taking
  // `String iso` or `Wrap[String iso]` with unconstrained (`[B]`) or nominal
  // top (`[B: Any #any]`) type parameters must remain `\noalloc\`.
  for(const char* tp : {"B", "B: Any #any"})
  {
    for(const char* ta : {"String iso", "Wrap[String iso]"})
    {
      SCOPED_TRACE(std::string("union generic iso typearg [") + tp + "] " + ta);
      std::string param(tp);
      std::string arg(ta);
      std::string src =
        "interface Wrap[X]\n"
        "  fun get(): X!\n"
        "trait T\n"
        "  fun \\noalloc\\ f[" + param + "](a: U128): U128\n"
        "trait U\n"
        "  fun \\noalloc\\ f[" + param + "](a: U128): U128\n";
      for(const char* name : {"C1", "C2", "C3", "C4", "C5"})
      {
        src += std::string("class ") + name + " is T\n"
          "  new create() => None\n"
          "  fun \\noalloc\\ f[" + param + "](a: (U128 | None)): U128 =>\n"
          "    match a | let n: U128 => n else 0 end\n";
      }
      for(const char* name : {"D1", "D2", "D3", "D4", "D5"})
      {
        src += std::string("class ") + name + " is U\n"
          "  new create() => None\n"
          "  fun \\noalloc\\ f[" + param + "](a: (U128 | None)): U128 =>\n"
          "    match a | let n: U128 => n else 0 end\n";
      }
      src +=
        "primitive P\n"
        "  fun \\noalloc\\ go(x: (T | U), y: U128): U128 => x.f[" + arg +
        "](y)\n"
        "actor Main\n"
        "  new create(env: Env) =>\n";
      for(const char* name : {"C1", "C2", "C3", "C4", "C5",
        "D1", "D2", "D3", "D4", "D5"})
        src += std::string("    P.go(") + name + ", 1)\n";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }
  }

  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("bare isect generic String iso ") + type);
    std::string x(type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m[B](a: U128): U128\n"
      "interface I\n"
      "  fun @m[B](a: (U128 | None)): U128\n";
    for(const char* name : {"C1", "C2", "C3", "C4", "C5"})
    {
      src += std::string("class ") + name + " is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m[B](a: (U128 | None)): U128 =>\n"
        "    match a | let n: U128 => n else 0 end\n";
    }
    src +=
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", y: U128): U128 => g[" + x + "](x, y)\n"
      "  fun \\noinline\\ g[X: I ref](x: X, y: U128): U128 =>\n"
      "    x.m[String iso](y)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";
    for(const char* name : {"C1", "C2", "C3", "C4", "C5"})
      src += std::string("    P.f(") + name + ", 1)\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Single-subtype bare devirtualization after `addressof x.m` gives `C` a slot
  // whose result is `(U32, (One & Two))`: `devirt_candidate_func` must still
  // devirtualize the call in `P.g` via `representation_name` equality.
  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("single-subtype tuple devirt after addressof ") +
      type);
    bool i_first = (type[1] == 'I');
    std::string x(type);
    std::string i_ret = i_first ? "(U32, One)" : "(U32, Two)";
    std::string t_ret = i_first ? "(U32, Two)" : "(U32, One)";
    std::string src =
      "use @ext[None](fn: @{(U128): (U32, (One & Two))})\n"
      "interface val One\n"
      "  fun one(): U8\n"
      "interface val Two\n"
      "  fun two(): U8\n"
      "primitive Both\n"
      "  fun one(): U8 => 1\n"
      "  fun two(): U8 => 2\n"
      "interface I\n"
      "  fun @m(a: U128): " + i_ret + "\n"
      "trait T\n"
      "  fun @m(a: U128): " + t_ret + "\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun @m(a: (U128 | None)): (U32, Both) => (1, Both)\n"
      "primitive P\n"
      "  fun take_ptr(x: " + x + ") => @ext(addressof x.m)\n"
      "  fun \\noalloc\\ f(x: " + x + "): U32 => g[" + x + "](x)\n"
      "  fun \\noinline\\ g[X: T ref](x: X): U32 => x.m(1)._1\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let c = C\n"
      "    P.take_ptr(c)\n"
      "    P.f(c)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Three-member intersection with concrete `iso` and `tag` instantiations of
  // the same generic plus an interface disjoint from the `tag` instantiation
  // must narrow to `U128` in all 6 member permutations.
  for(const char* type : {
    "(T1 & T2 & T3)", "(T1 & T3 & T2)", "(T2 & T1 & T3)",
    "(T2 & T3 & T1)", "(T3 & T1 & T2)", "(T3 & T2 & T1)"})
  {
    SCOPED_TRACE(std::string("3-member iso/tag concrete meet ") + type);
    std::string x(type);
    std::string src =
      "interface I\n"
      "  fun f(a: String iso): String iso\n"
      "class C[A]\n"
      "  new create() => None\n"
      "  fun f(a: A): A => consume a\n"
      "interface T1\n"
      "  fun @m(): (U128 | C[String iso])\n"
      "interface T2\n"
      "  fun @m(): (U128 | C[String tag])\n"
      "interface T3\n"
      "  fun @m(): (U128 | I)\n";
    for(const char* name : {"D1", "D2", "D3", "D4", "D5"})
    {
      src += std::string("class ") + name + "\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(): U128 => 1\n";
    }
    src +=
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + "): U128 => g[" + x + "](x)\n"
      "  fun \\noinline\\ g[X: T3 ref](x: X): U128 =>\n"
      "    match x.m() | let n: U128 => n else 0 end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";
    for(const char* name : {"D1", "D2", "D3", "D4", "D5"})
      src += std::string("    P.f(") + name + ")\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_g");
    EXPECT_TRUE(has_indirect_call_returning_i128("P$box_g"))
      << "P.g did not narrow result to i128 for " << type;
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Concrete classes met against an intersection of an interface with an iso
  // type argument and a provably disjoint interface must drop the classes in
  // all 6 member permutations. `T1` has 3 arms so `sort_narrowed_items` meets 2-arm
  // `T3` and `T2` first, forming `(Simple & HasIso[String iso])` before
  // meeting `Plain`/`Plain2`.
  for(const char* type : {
    "(T1 & T2 & T3)", "(T1 & T3 & T2)", "(T2 & T1 & T3)",
    "(T2 & T3 & T1)", "(T3 & T1 & T2)", "(T3 & T2 & T1)"})
  {
    SCOPED_TRACE(std::string("concrete vs isect with iso sibling ") + type);
    std::string x(type);
    std::string src =
      "interface HasIso[A]\n"
      "  fun f(a: A): A\n"
      "interface Simple\n"
      "  fun simple(): U8\n"
      "class Plain\n"
      "  new create() => None\n"
      "class Plain2\n"
      "  new create() => None\n"
      "interface T1\n"
      "  fun @m(): (U128 | Plain | Plain2)\n"
      "interface T2\n"
      "  fun @m(): (U128 | HasIso[String iso])\n"
      "interface T3\n"
      "  fun @m(): (U128 | Simple)\n";
    for(const char* name : {"D1", "D2", "D3", "D4", "D5"})
    {
      src += std::string("class ") + name + "\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(): U128 => 1\n";
    }
    src +=
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + "): U128 => g[" + x + "](x)\n"
      "  fun \\noinline\\ g[X: T3 ref](x: X): U128 =>\n"
      "    match x.m() | let n: U128 => n else 0 end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";
    for(const char* name : {"D1", "D2", "D3", "D4", "D5"})
      src += std::string("    P.f(") + name + ")\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_g");
    EXPECT_TRUE(has_indirect_call_returning_i128("P$box_g"))
      << "P.g did not narrow result to i128 for " << type;
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // 9-parameter bare method exercises pool-allocated parameter buffers (>8
  // params), and dual-arity calls on one anchor exercise the linked-list
  // parameter-count cache.
  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("9-param bare method ") + type);
    std::string x(type);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ @m(a1: U128, a2: U8, a3: U8, a4: U8, a5: U8,\n"
      "    a6: U8, a7: U8, a8: U8, a9: U8): U128\n"
      "interface I\n"
      "  fun @m(a1: (U128 | None), a2: U8, a3: U8, a4: U8, a5: U8,\n"
      "    a6: U8, a7: U8, a8: U8, a9: U8): (U128 | None)\n";
    for(const char* name : {"C", "D", "E", "F", "G"})
    {
      src += std::string("class ") + name + " is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a1: (U128 | None), a2: U8, a3: U8, a4: U8,\n"
        "    a5: U8, a6: U8, a7: U8, a8: U8, a9: U8): U128 =>\n"
        "    match a1 | let n: U128 => n else 0 end\n";
    }
    src +=
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + ", y: U128): U128 =>\n"
      "    g[" + x + "](x, y)\n"
      "  fun \\noinline\\ g[X: I ref](x: X, y: U128): U128 =>\n"
      "    match x.m(y, 1, 2, 3, 4, 5, 6, 7, 8)\n"
      "    | let n: U128 => n else 0 end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";
    for(const char* name : {"C", "D", "E", "F", "G"})
      src += std::string("    P.f(") + name + ", 1)\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_g");
    EXPECT_TRUE(has_indirect_call_returning_i128("P$box_g"))
      << "P.g did not narrow 9-param call result to i128 for " << type;
    EXPECT_FALSE(runtime_function_is_called_from("pony_alloc_small", "P$box_g"))
      << "P.g unexpectedly boxed U128 for " << type;
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* type : {"(I1 & I2 & T1 & T2)", "(T2 & I2 & T1 & I1)"})
  {
    SCOPED_TRACE(std::string("dual arity anchor cache ") + type);
    std::string x(type);
    std::string src =
      "interface I1\n"
      "  fun @m(a: (U128 | None)): (U128 | None)\n"
      "trait T1\n"
      "  fun \\noalloc\\ @m(a: U128): U128\n"
      "interface I2\n"
      "  fun @m(a: (U128 | None), b: U64): (U128 | None)\n"
      "trait T2\n"
      "  fun \\noalloc\\ @m(a: U128, b: U64): U128\n"
      "primitive P\n"
      "  fun \\noinline\\ g1[X: I1 ref](x: X, y: U128): U128 =>\n"
      "    match x.m(y) | let n: U128 => n else 0 end\n"
      "  fun \\noinline\\ g2[X: I2 ref](x: X, y: U128): U128 =>\n"
      "    match x.m(y, 2) | let n: U128 => n else 0 end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let x: (" + x + " | None) = None\n"
      "    match x\n"
      "    | let v: " + x + " =>\n"
      "      P.g1[" + x + "](v, 1)\n"
      "      P.g2[" + x + "](v, 1)\n"
      "    end";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_g1");
    assert_defined_function("P$box_g2");
    EXPECT_TRUE(has_indirect_call_returning_i128("P$box_g1"));
    EXPECT_TRUE(has_indirect_call_returning_i128("P$box_g2"));
    EXPECT_FALSE(runtime_function_is_called_from("pony_alloc_small",
      "P$box_g1"));
    EXPECT_FALSE(runtime_function_is_called_from("pony_alloc_small",
      "P$box_g2"));
  }
}

TEST_P(NoAllocTargetTest, NoAllocGeneratedForwardingMethodCases)
{
  // An `E` isn't a `(T & I)`, because `K2` does not satisfy `E.m`'s `V1`. That
  // must also be known when `E` has an iso type argument.
  for(const char* e_decl : {"class E is T\n", "class E[X] is T\n"})
  {
    bool generic = (e_decl[7] == '[');
    std::string e_use = generic ? "E[String iso]" : "E";
    SCOPED_TRACE(std::string("unmet method constraint ") + e_use);
    std::string src =
      "trait val V1\n"
      "trait val V2\n"
      "primitive K1 is V1\n"
      "primitive K2 is V2\n"
      "trait T\n"
      "  fun \\noalloc\\ m[Z: V1](a: (U32, String)): U32\n"
      "interface I\n"
      "  fun m[Z: V2](a: (U32, (String | None))): U32\n";
    for(const char* name : {"C0", "C1", "C2", "C3", "C4"})
    {
      src += std::string("class ") + name + " is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ m[Z: Any val](a: (U32, (String | None | Main)))\n"
        "    : U32 => a._1\n";
    }
    src += std::string(e_decl) +
      "  new create() => None\n"
      "  fun \\noalloc\\ m[Z: V1](a: (U32, String)): U32 => 2\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: (T & I), n: U32): U32 => g[(T & I)](x, n)\n"
      "  fun \\noinline\\ g[X: I ref](x: X, n: U32): U32 =>\n"
      "    x.m[K2]((n, \"a\"))\n"
      "  fun t(x: T, n: U32): U32 => x.m[K1]((n, \"a\"))\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";
    for(const char* name : {"C0", "C1", "C2", "C3", "C4"})
      src += std::string("    P.f(") + name + ", 1)\n";
    src += "    P.t(" + e_use + ", 1)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_g");
    EXPECT_TRUE(has_indirect_call_matching("P$box_g",
      [](llvm::Type* ty) { return ty->isIntegerTy(32); }));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // A `D` isn't a `(T & I)`, because of the incompatible `U32` vs `U8` return.
  // That must also be known when `D` has an iso type argument.
  for(const char* d_decl : {"class D is T\n", "class D[X] is T\n"})
  {
    bool generic = (d_decl[7] == '[');
    std::string d_use = generic ? "D[String iso]" : "D";
    SCOPED_TRACE(std::string("incompatible return ") + d_use);
    std::string src =
      "trait T\n"
      "  fun \\noalloc\\ m(): (U8 | U32)\n"
      "interface I\n"
      "  fun m(): U8\n";
    for(const char* name : {"C0", "C1", "C2", "C3", "C4"})
    {
      src += std::string("class ") + name + " is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ m(): U8 => 1\n";
    }
    src += std::string(d_decl) +
      "  new create() => None\n"
      "  fun \\noalloc\\ m(): U32 => 7\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: (T & I)): U32 => x.m(); 1\n"
      "  fun g(x: T): (U8 | U32) => x.m()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";
    for(const char* name : {"C0", "C1", "C2", "C3", "C4"})
      src += std::string("    P.f(") + name + ")\n";
    src += "    P.g(" + d_use + ")";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* pair : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("interface be with class tag fun ") + pair);
    std::string x(pair);
    std::string src =
      "trait tag T\n"
      "  fun \\noalloc\\ tag m(a: U32)\n"
      "interface tag I\n"
      "  be m(a: U32)\n";
    for(const char* name : {"C0", "C1", "C2", "C3", "C4"})
    {
      src += std::string("class tag ") + name + " is T\n"
        "  new tag create() => None\n"
        "  fun \\noalloc\\ tag m(a: U32) => while true do a end\n";
    }
    src +=
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + x + "): U32 => g[" + x + "](x)\n"
      "  fun g[X: T tag](x: X): U32 => x.m(1); 1\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";
    for(const char* name : {"C0", "C1", "C2", "C3", "C4"})
      src += std::string("    P.f(") + name + ")\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // `C0$tag_m_pQmoo__send` boxes `U128` into `(U128 | None)`.
  {
    SCOPED_TRACE("trait be noalloc boxing forwarding wrapper");
    const char* src =
      "class Holder\n"
      "  var v: (U128 | None) = None\n"
      "  new iso create() => None\n"
      "trait tag T\n"
      "  be \\noalloc\\ m(a: U128, h: Holder iso)\n"
      "class tag C0 is T\n"
      "  new tag create() => None\n"
      "  fun \\noalloc\\ tag m(a: (U128 | None), h: Holder iso): None =>\n"
      "    while true do h.v = a end\n"
      "class tag C1 is T\n"
      "  new tag create() => None\n"
      "  fun \\noalloc\\ tag m(a: (U128 | None), h: Holder iso): None =>\n"
      "    while true do h.v = a end\n"
      "primitive P\n"
      "  fun f(x: T, h: Holder iso) => x.m(1, consume h)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C0, Holder)\n"
      "    P.f(C1, Holder)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("trait be noalloc non-boxing forwarding wrapper");
    const char* src =
      "class Holder\n"
      "  var v: U128 = 0\n"
      "  new iso create() => None\n"
      "trait tag T\n"
      "  be \\noalloc\\ m(a: U128, h: Holder iso)\n"
      "class tag C0 is T\n"
      "  new tag create() => None\n"
      "  fun \\noalloc\\ tag m(a: U128, h: Holder iso): None =>\n"
      "    while true do h.v = a end\n"
      "class tag C1 is T\n"
      "  new tag create() => None\n"
      "  fun \\noalloc\\ tag m(a: U128, h: Holder iso): None =>\n"
      "    while true do h.v = a end\n"
      "primitive P\n"
      "  fun f(x: T, h: Holder iso) => x.m(1, consume h)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C0, Holder)\n"
      "    P.f(C1, Holder)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(bool boxing : {false, true})
  {
    SCOPED_TRACE(std::string("noalloc caller on trait be ") +
      (boxing ? "boxing" : "non-boxing"));
    std::string a_ty = boxing ? "(U128 | None)" : "U128";
    std::string field_init = boxing ? "(U128 | None) = None" : "U128 = 0";
    std::string src =
      "class Holder\n"
      "  var v: " + field_init + "\n"
      "  new iso create() => None\n"
      "trait tag T\n"
      "  be \\noalloc\\ m(a: U128, h: Holder iso)\n";
    for(const char* name : {"C0", "C1", "C2", "C3", "C4"})
    {
      src += std::string("class tag ") + name + " is T\n"
        "  new tag create() => None\n"
        "  fun \\noalloc\\ tag m(a: " + a_ty + ", h: Holder iso): None =>\n"
        "    while true do h.v = a end\n";
    }
    src +=
      "primitive P\n"
      "  fun \\noalloc\\ f(x: T, h: Holder iso): U32 => g[T](x, consume h)\n"
      "  fun g[X: T tag](x: X, h: Holder iso): U32 => x.m(1, consume h); 1\n"
      "actor Main\n"
      "  new create(env: Env) =>\n";
    for(const char* name : {"C0", "C1", "C2", "C3", "C4"})
      src += std::string("    P.f(") + name + ", Holder)\n";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    if(boxing)
    {
      EXPECT_TRUE(run_noalloc_check());
      EXPECT_TRUE(all_errors_are_behind_virtual_calls())
        << errors_text();
    }
    else
    {
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }
  }

  for(const char* u_type : {
    "((I & T1) | (I & T2))", "((T1 & I) | (T2 & I))"})
  {
    for(bool boxing : {false, true})
    {
      SCOPED_TRACE(std::string("union of be/fun isects ") + u_type +
        (boxing ? " boxing" : " non-boxing"));
      std::string u(u_type);
      std::string a_ty = boxing ? "(U128 | None)" : "U128";
      std::string field_init = boxing ? "(U128 | None) = None" : "U128 = 0";
      std::string src =
        "class Holder\n"
        "  var v: " + field_init + "\n"
        "  new iso create() => None\n"
        "interface tag I\n"
        "  be m(a: U128, h: Holder iso)\n"
        "trait tag T1\n"
        "  fun \\noalloc\\ tag m(a: U128, h: Holder iso)\n"
        "trait tag T2\n"
        "  fun \\noalloc\\ tag m(a: U128, h: Holder iso)\n";
      for(const char* name : {"C1", "C2", "C3"})
      {
        src += std::string("class tag ") + name + " is T1\n"
          "  new tag create() => None\n"
          "  fun \\noalloc\\ tag m(a: " + a_ty + ", h: Holder iso): None =>\n"
          "    while true do h.v = a end\n";
      }
      for(const char* name : {"D1", "D2", "D3"})
      {
        src += std::string("class tag ") + name + " is T2\n"
          "  new tag create() => None\n"
          "  fun \\noalloc\\ tag m(a: " + a_ty + ", h: Holder iso): None =>\n"
          "    while true do h.v = a end\n";
      }
      src +=
        "primitive P\n"
        "  fun \\noalloc\\ f(x: " + u + ", h: Holder iso): U32 =>\n"
        "    g[" + u + "](x, consume h)\n"
        "  fun g[X: I tag](x: X, h: Holder iso): U32 =>\n"
        "    x.m(1, consume h); 1\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.f(C1, Holder)\n"
        "    P.f(C2, Holder)\n"
        "    P.f(C3, Holder)\n"
        "    P.f(D1, Holder)\n"
        "    P.f(D2, Holder)\n"
        "    P.f(D3, Holder)";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      if(boxing)
      {
        EXPECT_TRUE(run_noalloc_check());
        EXPECT_TRUE(all_errors_report("a heap allocation")) << errors_text();
      }
      else
      {
        EXPECT_FALSE(run_noalloc_check()) << errors_text();
      }
    }
  }

  {
    SCOPED_TRACE("actor handler noalloc still checked");
    const char* src =
      "class Boxed\n"
      "  let n: U64 = 1\n"
      "  new create() => None\n"
      "trait tag T\n"
      "  be \\noalloc\\ m(a: U128)\n"
      "actor A is T\n"
      "  var held: (Boxed | None) = None\n"
      "  new create() => None\n"
      "  be \\noalloc\\ m(a: U128) => held = Boxed\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let t: T = A\n"
      "    t.m(1)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_report("a heap allocation")) << errors_text();
  }

  for(const char* kind : {"class", "actor"})
  {
    SCOPED_TRACE(std::string("concrete ") + kind + " new noalloc checked");
    std::string src =
      "class Boxed\n"
      "  let n: U64 = 1\n"
      "  new create() => None\n" +
      std::string(kind) + " C\n"
      "  var held: Boxed\n"
      "  new \\noalloc\\ create() => held = Boxed\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    C";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_report("a heap allocation")) << errors_text();
  }

  for(const char* t2_decl : {
    "  be \\noalloc\\ m(a: U128, h: Holder iso)\n",
    "  fun \\noalloc\\ tag m(a: (U128 | None), h: Holder iso)\n"})
  {
    SCOPED_TRACE(std::string("multi-hop trait be noalloc ") + t2_decl);
    std::string src =
      "class Holder\n"
      "  var v: (U128 | None) = None\n"
      "  new iso create() => None\n"
      "trait tag T1\n"
      "  be \\noalloc\\ m(a: U128, h: Holder iso)\n"
      "trait tag T2 is T1\n" +
      std::string(t2_decl) +
      "class tag C0 is T2\n"
      "  new tag create() => None\n"
      "  fun \\noalloc\\ tag m(a: (U128 | None), h: Holder iso): None =>\n"
      "    while true do h.v = a end\n"
      "class tag C1 is T2\n"
      "  new tag create() => None\n"
      "  fun \\noalloc\\ tag m(a: (U128 | None), h: Holder iso): None =>\n"
      "    while true do h.v = a end\n"
      "primitive P\n"
      "  fun f1(x: T1, h: Holder iso) => x.m(1, consume h)\n"
      "  fun f2(x: T2, h: Holder iso) => x.m(1, consume h)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f1(C0, Holder)\n"
      "    P.f1(C1, Holder)\n"
      "    P.f2(C0, Holder)\n"
      "    P.f2(C1, Holder)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}
