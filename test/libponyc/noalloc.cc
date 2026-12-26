#include <gtest/gtest.h>
#include <platform.h>
#include <lto_attributes.h>

#include <codegen/genopt.h>
#include <heap_to_stack.h>
#include <noalloc_check.h>

#include "util.h"

#include "llvm_config_begin.h"

#include <llvm/IR/Module.h>
#include <llvm/AsmParser/Parser.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/IR/DiagnosticInfo.h>
#include <llvm/IR/DiagnosticPrinter.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Transforms/IPO/ElimAvailExtern.h>
#include <llvm/Analysis/AliasAnalysis.h>
#include <llvm/Analysis/CGSCCPassManager.h>

#include "llvm_config_end.h"

#include <algorithm>
#include <string>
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
// function in an intersection. The most specific of the two decides whether the
// call sends a message. If they are as specific as each other, the first one
// does.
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

  for(const char* constraint : {"(Fn & Act)", "(Act & Fn)",
    "(NoAllocBeh & Fn)", "(NoAllocBeh & NoAllocF)"})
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

  TearDown();
  SetUp();

  // Fn doesn't say that its method is 'noalloc'.
  std::string traits = isect_with_behaviour("(Fn & NoAllocBeh)", "x.f()");
  TEST_ERRORS_1(traits.c_str(),
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method");
}

TEST_F(NoAllocVirtualCallTest, NoAllocCallsIsectWithMoreSpecificFunction)
{
  for(const char* constraint : {"(Beh & NoAllocF)", "(NoAllocF & Beh)",
    "(NoAllocF & NoAllocBeh)", "(NoAllocF & Act)"})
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
  // A's method needs a concrete type argument and doesn't get one. The object's
  // own method is still a subtype of it, so it's noalloc.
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

  TEST_COMPILE(src);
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
    {"A: ((Safe | Bad) & (Safe | Bad2))", "(A | Safe)", "a.name()"},
    {"B: Any #read, A: ((Safe | Bad) & (Safe | Bad2))", "B->A", "a.name()"},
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
    {"A: ((Act tag | Safe tag) & (Act2 tag | Safe tag))", "A", "a.>name()"}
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
    {"A: ((SafeTrait | Bad tag) & (SafeTrait | Bad2 tag))", "A", "a.name()",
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
    {"A: ((Act tag | SafeTrait) & (Act2 tag | SafeTrait))", "A", "a.name()",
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
      "a.>name()", behaviour}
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
    "A: ((ArgP | Bad) & (ArgAny | Bad2))", "A", "a.arg[U8]()").c_str(), "expr",
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method",
    "this method doesn't accept the type arguments of the call"));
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
    {"A: (SafeTrait & (SafeAct tag | SafeTag tag))",
      "iftype A <: SafeAct tag then None else a.name() end"},
    {"B: SafeTag tag, A: ((Act tag | B!) & (Safe tag | B!))", "a.name()"},
    {"X: U8, A: (SafeG[X] & (ActG tag | ClassG tag))", "a.name()"}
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
  // Every type is an I0 and an I1, so there are 2^count ways to take one of
  // those. With a count of 12, that's more than GUARD_POSSIBLE_LIMIT. At the
  // limit, the call is an error, also if A can only be a Safe. In the row with
  // SafeAct, A can be an actor, and lookup gives a behaviour. In the last row,
  // Bad2 is a member and lookup gives a function, so the compiler doesn't check
  // the possible types.
  const char* not_noalloc =
    "a 'noalloc' method cannot make a virtual call to a non-'noalloc' method";
  const char* behaviour =
    "a 'noalloc' method cannot call a behaviour, because calling one sends a "
    "message";

  struct { const char* first; int count; const char* rest; const char* error; }
    cases[] =
  {
    {"", 3, "(Safe tag | Bad tag) & (Safe tag | Bad2 tag)", NULL},
    {"", 12, "(Safe tag | Bad tag) & (Safe tag | Bad2 tag)", not_noalloc},
    {"", 3, "(Act tag | Safe tag) & (Act2 tag | Safe tag)", NULL},
    {"", 12, "(Act tag | Safe tag) & (Act2 tag | Safe tag)", behaviour},
    {"(Act tag | SafeAct tag) & ", 12,
      "(SafeAct tag | SafeTag tag) & SafeTrait", behaviour},
    {"", 12, "Bad2 tag", NULL}
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.first + std::to_string(c.count) + " " + c.rest);
    std::string constraint = std::string("A: (") + c.first;

    for(int i = 0; i < c.count; i++)
      constraint += "(I0 | I1) & ";

    std::string src = noalloc_call_program((constraint + c.rest + ")").c_str(),
      "A", "a.name()") + "\ninterface tag I0\ninterface tag I1";

    if(c.error == NULL)
    {
      DO(test_compile(src.c_str(), "verify"));
    } else {
      const char* errs[] = {c.error, NULL};
      DO(test_expected_errors(src.c_str(), "expr", errs));
    }

    TearDown();
    SetUp();
  }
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

class NoAllocLTOTest : public PassTest
{
protected:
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
  // with "performs <description>".
  bool all_errors_report(const char* description)
  {
    std::string suffix = std::string("performs ") + description;

    for(auto &message : errors)
    {
      if((message.size() < suffix.size()) ||
        (message.compare(message.size() - suffix.size(), suffix.size(),
          suffix) != 0))
        return false;
    }

    return !errors.empty();
  }

  // Check a program without violations, except that its `\noalloc\` methods
  // put a number of up to 32 bits in an object. A 64-bit target stores such a
  // number in the pointer. A 32-bit target allocates a box for it.
  void check_small_number_in_object(
    const char* ilp32_error = "a heap allocation")
  {
    bool violations = run_noalloc_check();

    if(target_is_ilp32(opt.triple))
      EXPECT_TRUE(all_errors_report(ilp32_error)) << errors_text();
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
  // same types. It boxes the U128, and only T2.f is \noalloc\. The boxing must
  // be reported whichever of the two ponyc finds first.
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
    "  fun two(t: T2, n: U128): U64 => t.f(n)";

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

  // Without a call through T2, the allocation is allowed.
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
  // C implements both members, so the \noalloc\ of T2.f applies to it.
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
    "  fun f(x: (T1 & T2), n: U128): U64 => x.f(n)";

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

TEST_F(NoAllocLTOTest, NoAllocCallOfUnmarkedMethodWithBareCallOnIntersection)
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
    check_small_number_in_object("a virtual call that can allocate");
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

TEST_F(NoAllocLTOTest, NoAllocBareCallWithSmallNumberInTupleArgument)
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
    check_small_number_in_object("a virtual call that can allocate");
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

TEST_F(NoAllocLTOTest, NoAllocBareCallWithTypeArgumentOfOtherMember)
{
  // Only B's method can take K2, and only A's is \noalloc\. An object's own
  // method is a subtype of both. On 64-bit targets U8 -> (U8 | None) uses a
  // tagged pointer, so C's and D's forwarding methods are \noalloc\. On 32-bit
  // targets that conversion boxes U8, and (A & B) does not mark the method
  // \noalloc\ because A's constraint rejects K2.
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
    bool violations = run_noalloc_check();

    if(target_is_ilp32(opt.triple))
      EXPECT_TRUE(all_errors_report("a virtual call that can allocate")) <<
        errors_text();
    else
      EXPECT_FALSE(violations) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocBareCallOnUnionWithIntersection)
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
    bool violations = run_noalloc_check();

    if(target_is_ilp32(opt.triple))
    {
      // On 32-bit targets, K.@m heap-boxes U8 -> (U8 | None) and P.f makes a
      // virtual call whose C/D forwarding methods are not marked \noalloc\.
      EXPECT_TRUE(violations);
      bool saw_alloc = false;
      bool saw_vcall = false;

      for(const auto& msg : errors)
      {
        if(msg.find("performs a heap allocation") != std::string::npos)
          saw_alloc = true;
        else if(msg.find("performs a virtual call that can allocate") !=
          std::string::npos)
          saw_vcall = true;
        else
          ADD_FAILURE() << "Unexpected error: " << msg;
      }

      EXPECT_TRUE(saw_alloc) << errors_text();
      EXPECT_TRUE(saw_vcall) << errors_text();
    } else {
      EXPECT_FALSE(violations) << errors_text();
    }
  }
}

TEST_F(NoAllocLTOTest, NoAllocBareCallWithNumberForObject)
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
    check_small_number_in_object("a virtual call that can allocate");
  }
}

TEST_F(NoAllocLTOTest, NoAllocMethodOfIntersectionMemberThatObjectDoesNotHave)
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
    check_small_number_in_object();
  }
}

TEST_F(NoAllocLTOTest, NoAllocMethodOfIntersectionMemberCalledWithOtherTypes)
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
      check_small_number_in_object();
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
  // The method that the intersection gives C has the parameters of I's method.
  // C's own method takes one less, so C's method for the call is only a trap.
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

TEST_F(NoAllocLTOTest, NoAllocOfBareMethodThatOnlyTraps)
{
  // N isn't a J (N.@m takes (U32, U32) rather than U8), so N is not a
  // possible target of the call in g. N's forwarding method for (T & I)'s U8
  // signature also only traps and makes no box.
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
  // C implements the \noalloc\ method, and a call through T boxes its result.
  const char* src =
    "trait T\n"
    "  fun \\noalloc\\ @m(a: U32): (String | U128)\n"
    "\n"
    "class C is T\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ @m(a: U32): U128 => 1\n"
    "\n"
    "primitive P\n"
    "  fun f(x: T): (String | U128) => x.m(1)\n"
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
  // f can call N's method, which isn't \noalloc\. An unrelated call on (T & I)
  // must not mark N's method \noalloc\ (ponylang/ponyc#8695).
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
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_report("a virtual call that can allocate")) <<
      errors_text();
  }
}

#ifndef PLATFORM_IS_ILP32
TEST_F(NoAllocLTOTest, NoAllocOfBareMethodThatReturnsNumberInPointer)
{
  // f can call N's method, which isn't \noalloc\. An unrelated call on (T & I)
  // must not mark N's method \noalloc\ (ponylang/ponyc#8695).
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
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_report("a virtual call that can allocate")) <<
      errors_text();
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
  // f can call N's method, which isn't \noalloc\. An unrelated call on (T & I)
  // must not mark N's method \noalloc\ (ponylang/ponyc#8695).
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
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_report("a virtual call that can allocate")) <<
      errors_text();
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
  // K2 does not meet A's constraint, and B's method is not \noalloc\. Neither
  // member guarantees \noalloc\ for K2, so the intersection method is not
  // marked \noalloc\ in either member order.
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
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_report("a virtual call that can allocate")) <<
      errors_text();
  }
}

#ifndef PLATFORM_IS_ILP32
TEST_F(NoAllocLTOTest, NoAllocOfTypesFoundInAnyOrder)
{
  // The method for the call boxes the U128 like the one that has the trait's
  // types, which is \noalloc\, and the call's U32 argument fits the trait's
  // (Named val | U32) parameter. The compiler finds D before or after the call
  // on C, depending on the order in create. A hash of the names gives the
  // order in which D gets methods from the trait and from the intersection, so
  // try several names. This needs a U32 that isn't boxed, so not a 32-bit
  // target.
  for(const char* name : {"Ta", "Tb", "Tc", "Td", "Te", "Tf", "Tg", "Th"})
  {
    std::string trait(name);

    std::string type = "(" + trait + " & I)";
    SCOPED_TRACE(type);
    std::string types =
      "interface Named\n"
      "  fun name(): String\n"
      "\n"
      "trait " + trait + "\n"
      "  fun \\noalloc\\ @m(a: U128, b: (Named val | U32)): U32\n"
      "\n"
      "interface I\n"
      "  fun @m(a: U128, b: U32): U32\n"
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
      "  fun \\noalloc\\ f(x: " + type + ", b: U32): U32 =>\n"
      "    g[" + type + "](x, b)\n"
      "  fun g[X: I ref](x: X, b: U32): U32 => x.m(3, b)\n"
      "\n"
      "actor Main\n"
      "  fun later() => P.f(D, 4)\n"
      "\n"
      "  new create(env: Env) =>\n";

    for(const char* calls : {"    later()\n    P.f(C, 4)",
      "    P.f(C, 4)\n    later()"})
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
  // is reported once, against the callee.
  const char* src =
    "class C\n"
    "  fun \\noalloc\\ make(): String =>\n"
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
  "a heap allocation. For a call in a \\noalloc\\ method that omits arguments, "
  "it runs the default arguments and converts the other arguments and the "
  "result. None of that is allowed to allocate. If a default argument "
  "allocates, write the argument in the call";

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

TEST_F(NoAllocLTOTest, OmittedDefaultThatNeedsABox)
{
  // A box for a U8 isn't on the heap on a 64-bit target.
  opt.release = true;
  std::string src = omitted_default_program("(U8 | Nothing)", "3", "3",
    quiet_caller + more_classes("(U8 | Nothing)", "3"), more_classes_main);
  TEST_COMPILE(src.c_str());
  DO(check_small_number_in_object(fills_defaults_error));
}

TEST_F(NoAllocLTOTest, OmittedDefaultThatAnIndirectCallCannotUse)
{
  // In a call that isn't in the `\noalloc\` method itself, reach has to know
  // that the default argument doesn't allocate.
  std::pair<const char*, const char*> cases[] = {{"Any", "Make()"},
    {"U64", "(if true then 3 else 4 end)"}, {"(U64 | Nothing)", "U64(3)"}};

  for(auto& c : cases)
  {
    SCOPED_TRACE(std::string(c.first) + " = " + c.second);
    TearDown();
    SetUp();
    opt.release = true;
    std::string src = omitted_default_program(c.first, c.second, c.second,
      indirect_caller + more_classes(c.first, c.second), more_classes_main);
    TEST_COMPILE(src.c_str());
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_report("a virtual call that can allocate")) <<
      errors_text();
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

  template <typename Pass> void run()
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
    Pass().run(*module, MAM);
    ctx.setDiagnosticHandlerCallBack(nullptr, nullptr);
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
};

TEST_F(NoAllocIRTest, KeepsCCallsThatNoAllocMethodsReach)
{
  parse(
    "define ptr @pony_ctx() { ret ptr null }\n"
    "define ptr @pony_create() { ret ptr null }\n"
    "define void @method() #0 {\n"
    "  call ptr @pony_ctx()\n"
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
  EXPECT_FALSE(kept("other", "pony_create"));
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
    // The address is still the one of the original.
    EXPECT_TRUE(module->getFunction(name)->isDeclaration());
    auto copy = module->getFunction(std::string(name) + ".noalloc_copy");
    ASSERT_NE(nullptr, copy);
    EXPECT_TRUE(copy->hasInternalLinkage());
    EXPECT_FALSE(copy->hasAddressTaken());
  }

  EXPECT_EQ(2u, module->getFunction("imported")->getNumUses());

  // The address of an ordinary method doesn't matter. The table keeps pointing
  // to a function with a body, so LTO can still inline a call through it.
  auto ordinary = module->getFunction("ordinary");
  EXPECT_TRUE(ordinary->hasInternalLinkage());
  EXPECT_EQ(2u, ordinary->getNumUses());
  EXPECT_FALSE(module->getFunction("marked")->isDeclaration());
  EXPECT_FALSE(module->getFunction("unrelated")->isDeclaration());

  run<llvm::EliminateAvailableExternallyPass>();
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
    "@llvm.compiler.used = appending global [2 x ptr] "
      "[ptr @table, ptr @kept], section \"llvm.metadata\"\n"
    "@table = private constant [1 x ptr] [ptr @method], "
      "!pony.noalloc.methods !0\n"
    "@kept = internal global i32 0\n"
    "define internal void @method() #0 {\n"
    "  call void @helper()\n"
    "  ret void\n"
    "}\n"
    "define internal void @helper() #1 { ret void }\n"
    "attributes #0 = { \"pony.noalloc\" \"pony.generated\" }\n"
    "attributes #1 = { \"pony.generated\" }\n"
    "!0 = !{}\n");
  run<pony::NoAllocCheck>();
  EXPECT_TRUE(errors.empty());
  EXPECT_EQ(nullptr, module->getFunction("method"));
  EXPECT_EQ(nullptr, module->getFunction("helper"));
  EXPECT_EQ(nullptr, module->getNamedGlobal("table"));
  EXPECT_NE(nullptr, module->getNamedGlobal("kept"));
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
    EXPECT_TRUE(all_errors_report("a virtual call that can allocate")) <<
      errors_text();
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

  // A call-specific method on (T & I) must not mark an unrelated NotT's
  // forwarding method \noalloc\ even when NotT implements another \noalloc\
  // trait Key sharing the same base signature.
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

    auto module = llvm::unwrap(compile->module);
    llvm::Function* key_fn = nullptr;
    llvm::Function* i_fn = nullptr;

    for(auto& fn : *module)
    {
      auto name = fn.getName();

      if(!name.starts_with("NotT$m_Q"))
        continue;

      if(name.contains("Array"))
        i_fn = &fn;
      else if(name.contains("String"))
        key_fn = &fn;
    }

    ASSERT_NE(nullptr, key_fn);
    ASSERT_NE(nullptr, i_fn);
    EXPECT_TRUE(key_fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(i_fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  // Negative control: a \noalloc\ caller calling I.@m via a non-\noalloc\
  // helper must be rejected when NotT is reachable, even if both(x: (T & I))
  // is also called.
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
    EXPECT_TRUE(all_errors_report("a virtual call that can allocate")) <<
      errors_text();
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
    EXPECT_TRUE(all_errors_report("a virtual call that can allocate")) <<
      errors_text();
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
    EXPECT_TRUE(all_errors_report("a virtual call that can allocate")) <<
      errors_text();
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

  // When an undecided iftype guard precedes a \noalloc\ specialization and the
  // guarded specialization is not \noalloc\, the union call must not be marked
  // \noalloc\.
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
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_report("a virtual call that can allocate")) <<
      errors_text();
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

  // When every union branch has an intersection member guaranteeing \noalloc\
  // without boxing, a \noalloc\ caller passes in every member order.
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
    EXPECT_TRUE(all_errors_report("a virtual call that can allocate")) <<
      errors_text();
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
  // attributes, even when it has ifdef-excluded literals and trapping
  // forwarding wrappers.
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
  EXPECT_TRUE(runtime_function_is_called_from("llvm.trap", "TrapClass$m_"));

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
  // (IBe & IBox) also participates. That wrapper must carry PONY_ATTR_NOALLOC
  // so a \noalloc\ vtable call on ITag passes.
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
    {
      found_fwd = true;
      EXPECT_TRUE(fn.hasFnAttribute(PONY_ATTR_NOALLOC))
        << fn.getName().str() << " missing PONY_ATTR_NOALLOC";
    }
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
    EXPECT_TRUE(all_errors_report("a virtual call that can allocate")) <<
      errors_text();
  }

  // Bad[Box iso] provides T[Box tag] rather than T[Box iso], while
  // Bad[Box iso^] could provide T[Box iso] and shares one reach type with
  // Bad[Box iso]; virtual-call checking must conservatively keep Bad as a
  // possible target.
  {
    SCOPED_TRACE("ephemeral iso safety");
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
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_report("a virtual call that can allocate")) <<
      errors_text();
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
  // interface's bare method are excluded from virtual-call analysis, and
  // distinct machine-word forwarding wrappers (bare U32 vs U128, tuple
  // (U32, U32) vs (U32, I32)) emit llvm.trap().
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
    EXPECT_TRUE(runtime_function_is_called_from("llvm.trap", "Big$m_"));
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
    EXPECT_TRUE(runtime_function_is_called_from("llvm.trap", "UI$m_"));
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
    EXPECT_TRUE(all_errors_report("a virtual call that can allocate")) <<
      errors_text();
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
  // A call on a non-\noalloc\ intersection (I & J) must not inherit \noalloc\
  // from an unrelated trait Key that shares I's signature on C.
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
        << "non-\\noalloc\\ (I & J) inherited \\noalloc\\ via converts_like on "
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
  // A primitive's ref method can only run via FFI (PONY_ATTR_NEEDS_FFI).
  // Virtual calls through a vtable (>= 5 concrete subtypes) must skip it just
  // like direct calls do.
  std::string types =
    "use @pony_os_errno[I32]()\n"
    "\n"
    "interface I\n"
    "  fun ref m(): I32\n"
    "\n"
    "primitive NeedsFFI\n"
    "  fun ref m(): I32 => @pony_os_errno()\n"
    "\n";
  std::string calls;

  for(const char* name : {"C1", "C2", "C3", "C4", "C5"})
  {
    types += std::string("class ") + name + "\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ ref m(): I32 => 1\n"
      "\n";
    calls += std::string("    P.f(") + name + ")\n";
  }

  std::string src = types +
    "primitive P\n"
    "  fun \\noalloc\\ f(x: I ref): I32 => g(x)\n"
    "  fun g(x: I ref): I32 => x.m()\n"
    "  fun reach_prim(x: I ref): I32 =>\n"
    "    match x\n"
    "    | let p: NeedsFFI ref => p.m()\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n" + calls +
    "    P.reach_prim(C1)";

  opt.release = true;
  TEST_COMPILE(src.c_str());
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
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
  // Forwarding wrappers must not inherit \noinline\, \inline\, or \inline(N)\
  // from either intersection member's declaration in either member order.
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

TEST_F(NoAllocLTOTest, NoAllocBareCallMeetEdgeCases)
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

  // Ephemeral iso/iso^ type arguments merged into one reach type: meeting
  // (U128 | Wrap[String iso]) & (U128 | Wrap[String iso^]) must not drop Wrap
  // and narrow to U128 in either member order.
  for(const char* pair : {"(I & T1[X] & T2)", "(I & T2 & T1[X])"})
  {
    SCOPED_TRACE(std::string("iso/iso^ union arm ") + pair);
    std::string with_iso(pair);
    with_iso.replace(with_iso.find("X"), 1, "String iso");
    std::string with_eph(pair);
    with_eph.replace(with_eph.find("X"), 1, "String iso^");
    std::string src =
      "class val Wrap[X]\n"
      "  new val create() => None\n"
      "\n"
      "interface T1[X]\n"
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

  // Union arm-count cap: meeting M1..M6 (each 3 arms: None | LAi | LBi)
  // produces 1 + 2^6 = 65 > MEET_MAX_UNION_ARMS (64) surviving arms before
  // reaching M7 (4 arms: None | U8 | U16 | U32), so overflow falls back to
  // checked `Any val` (`C$m_o_v`) instead of narrowing to void `None`
  // (`C$m_o`).
  {
    std::string src;
    for(int i = 1; i <= 6; i++)
    {
      std::string s = std::to_string(i);
      src += "interface val LA" + s + "\n  fun fa" + s + "(): U8\n";
      src += "interface val LB" + s + "\n  fun fb" + s + "(): U8\n";
      src += "trait M" + s + "\n  fun @m(): (None | LA" + s + " | LB" + s +
        ")\n";
    }
    src +=
      "trait M7\n"
      "  fun @m(): (None | U8 | U16 | U32)\n"
      "interface I\n"
      "  fun @m(): Any val\n"
      "class C is (M1 & M2 & M3 & M4 & M5 & M6 & M7)\n"
      "  new create() => None\n"
      "  fun @m(): None => None\n"
      "class D is (M1 & M2 & M3 & M4 & M5 & M6 & M7)\n"
      "  new create() => None\n"
      "  fun @m(): None => None\n"
      "primitive P\n"
      "  fun f(x: (I & M1 & M2 & M3 & M4 & M5 & M6 & M7)): Any val =>\n"
      "    g[(I & M1 & M2 & M3 & M4 & M5 & M6 & M7)](x)\n"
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
    bool violations = run_noalloc_check();
    if(target_is_ilp32(opt.triple))
    {
      EXPECT_TRUE(violations);
      bool saw_alloc = false;
      bool saw_vcall = false;
      for(const auto& msg : errors)
      {
        if(msg.find("performs a heap allocation") != std::string::npos)
          saw_alloc = true;
        else if(msg.find("performs a virtual call that can allocate") !=
          std::string::npos)
          saw_vcall = true;
        else
          ADD_FAILURE() << "Unexpected error: " << msg;
      }
      EXPECT_TRUE(saw_alloc) << errors_text();
      EXPECT_TRUE(saw_vcall) << errors_text();
    } else {
      EXPECT_FALSE(violations) << errors_text();
    }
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
      EXPECT_EQ(mod->getFunction("C$m_2Too_v"), nullptr)
        << "Uncalled interface wrapper C$m_2Too_v should not be generated for "
        << variant << " " << type;
      EXPECT_EQ(mod->getFunction("C$m_o_v"), nullptr)
        << "Uncalled trait wrapper C$m_o_v should not be generated for "
        << variant << " " << type;
      EXPECT_NE(mod->getFunction("C$m_2ToW_v"), nullptr)
        << "Expected non-U128 element-0 tuple method C$m_2ToW_v for "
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

  // Reach merges `(I & T[String iso^])` and `(I & T[String iso])` into one
  // reach_type_t. Reaching `(I & T[String iso^])` first (via a direct local
  // initialized from `D[String iso^]`) must not select `iftype X! <: Any iso`
  // (`U128`) for a call on `(I & T[String iso])` holding `C[String iso]`
  // (which returns None).
  for(const char* pair : {"(I & T[String iso])", "(T[String iso] & I)"})
  {
    std::string seed_pair = (pair[1] == 'I') ?
      "(I & T[String iso^])" : "(T[String iso^] & I)";
    SCOPED_TRACE(std::string("iso^ iftype seed ") + pair);
    std::string x(pair);
    std::string src =
      "trait T[X]\n"
      "  fun @m(): U128 iftype X! <: Any iso\n"
      "  fun @m(): (U128 | None)\n"
      "interface I\n"
      "  fun @m(): Any val\n"
      "class C[X] is T[X]\n"
      "  new create() => None\n"
      "  fun @m(): U128 iftype X! <: Any iso => 1\n"
      "  fun @m(): (U128 | None) => None\n"
      "class D[X] is T[X]\n"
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

  // Reach-merged `iso^` seed with a `\noalloc\` specialization must not mark
  // a non-`\noalloc\` call forwarding method on `C[String iso]` as `\noalloc\`.
  // `T`/`C`/`D` take `(U8, Any val)` while `I` takes `(U8, String)` — same
  // storage mangle (`2TCo`) on both 32-bit and 64-bit, but distinct mangled
  // names so `C`'s forwarding wrapper is driven by `members_guarantee_noalloc`.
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
      "trait T[X]\n"
      "  fun \\noalloc\\ @m(a: (U8, Any val)): Any val iftype X! <: Any iso\n"
      "  fun @m(a: (U8, Any val)): Any val\n"
      "interface I\n"
      "  fun @m(a: (U8, String)): Any val\n"
      "class C[X] is T[X]\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U8, Any val)): Any val\n"
      "    iftype X! <: Any iso => Ok\n"
      "  fun @m(a: (U8, Any val)): Any val => Boxed\n"
      "class D[X] is T[X]\n"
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

  // Method-typearg ephemerality: `Wrap[String iso^]` and `Wrap[String iso]`
  // share `genname_fun` (`m__Wrap_String_iso_ref`), while `Wrap[String iso^]`
  // satisfies `HasIso` (`get(): String iso`) and `Wrap[String iso]` does not
  // (`get(): String tag`). Seeding `x.m[Wrap[String iso^]]()` before calling
  // `x.m[Wrap[String iso]]()` must not narrow the shared generic bare method
  // via `iftype Z <: HasIso`.
  for(const char* type : {"(I & T)", "(T & I)"})
  {
    SCOPED_TRACE(std::string("method typearg iso^ seed ") + type);
    std::string x(type);
    std::string src =
      "interface HasIso\n"
      "  fun get(): String iso\n"
      "interface Wrap[X]\n"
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
    EXPECT_TRUE(has_indirect_call_returning_ptr("P$box_g"))
      << "Expected pointer-returning indirect call in P.g for " << type;
    EXPECT_FALSE(has_indirect_call_returning_i128("P$box_g"))
      << "Method typearg iso^ seed poisoned narrowing to i128 for " << type;
  }

  // Method-typearg ephemerality in `members_guarantee_noalloc`: seeding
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
      "interface Wrap[X]\n"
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

  // Ephemeral-dependent `\noalloc\` `TK_METHODGROUP` default with a narrower
  // `iftype` specialization (`U128` vs `(U128 | Ok)`) must not mark a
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

  // Constrained `\noalloc\` default method (`Z: HasIso`) on a member whose
  // typeargs depend on ephemerality must fail `typeparams_have_top_constraints`
  // so seeding `Wrap[String iso^]` does not mark `C`'s allocating
  // `Wrap[String iso]` forwarding wrapper `\noalloc\`.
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
      "interface Wrap[X]\n"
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

  // Machine word met against an `iso^` interface with an `iftype` must fail
  // closed in `concrete_disjoint_from_other` and keep `(U128 | U64)` (`o`)
  // instead of dropping `U128` to `U64` (`W`).
  for(const char* pair : {"(T1 & T2)", "(T2 & T1)"})
  {
    SCOPED_TRACE(std::string("machine word vs iso^ iftype interface ") + pair);
    std::string x(pair);
    std::string src =
      "interface val Iface[X]\n"
      "  fun box eq(y: U128): U8 iftype X! <: Any iso\n"
      "  fun box eq(y: U128): (Bool | U8)\n"
      "trait T1\n"
      "  fun @m(): (U128 | U64)\n"
      "trait T2\n"
      "  fun @m(): (Iface[String iso^] | U64)\n"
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
    EXPECT_TRUE(has_indirect_call_returning_ptr("P$box_g"))
      << "U128 arm was wrongly dropped against iso^ iftype interface for "
      << pair;
    auto mod = llvm::unwrap(compile->module);
    EXPECT_NE(mod->getFunction("C$m_o_v"), nullptr)
      << "Expected boxed C$m_o_v for " << pair;
  }

  // Reach-merged `T[String iso^]`/`T[String iso]` with a default method
  // returning `Box[A!]` (no `iftype` guard) must not narrow `(U32, Any val)`
  // to `(U32, Box[String iso] val)` for a `T[String iso]` receiver returning
  // `(U32, Box[String tag] val)`.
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
      "trait T[A]\n"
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
          st->getName().contains("Box_String_iso");
      }))
      << "Call wrongly narrowed to Box[String iso] via merged iso^ for "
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
      "class Box[X]\n"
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

  // Exponential tuple-alias and intersection-alias DAGs must hit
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
    SCOPED_TRACE("intersection alias DAG budget");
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
    EXPECT_TRUE(has_indirect_call_returning_ptr("P$box_g"))
      << "Expected D4 to hit TYPE_WALK_BUDGET and keep checked ptr ABI";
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
  // so the match does not box.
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
      "    match x.m() | let _: ((U128, Two) | None) => 1 else 0 end\n"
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
  // dynamic matching (`gen_box`) finds it in `reach`. `Wrap[String iso]` keeps
  // narrowing off so `f1` and `f2` collide on `m__Wrap_String_iso_ref_2TCo_v`.
  for(const char* type : {"(T1 & T2[(U8, Two)])", "(T2[(U8, Two)] & T1)"})
  {
    SCOPED_TRACE(std::string("refined combined_result gen_box ") + type);
    std::string x(type);
    std::string src =
      "interface Wrap[X]\n"
      "  fun get(): X!\n"
      "interface val One\n"
      "  fun one(): U8\n"
      "interface val Two\n"
      "  fun two(): U8\n"
      "class val Both is (One & Two)\n"
      "  new val create() => None\n"
      "  fun one(): U8 => 1\n"
      "  fun two(): U8 => 2\n"
      "interface T1\n"
      "  fun @m[Z](): (U8, One)\n"
      "interface T2[R]\n"
      "  fun @m[Z](): R\n"
      "class C\n"
      "  new create() => None\n"
      "  fun @m[Z](): (U8, Both) => (1, Both)\n"
      "primitive P\n"
      "  fun f1[X: T1 ref](x: X): (U8, One) => x.m[Wrap[String iso]]()\n"
      "  fun f2[R, X: T2[R] ref](x: X): U8 =>\n"
      "    match x.m[Wrap[String iso]]()\n"
      "    | let p: ((U8, Both) | None) => 1\n"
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
    std::string src =
      "interface Wrap[X]\n"
      "  fun get(): X!\n"
      "interface val One\n"
      "  fun one(): U8\n"
      "interface val Two\n"
      "  fun two(): U8\n"
      "class val Both is (One & Two)\n"
      "  new val create() => None\n"
      "  fun one(): U8 => 1\n"
      "  fun two(): U8 => 2\n"
      "interface T1\n"
      "  fun @m[Z](x: U8 = 1): (U8, One)\n"
      "interface T2[R]\n"
      "  fun @m[Z](x: U8 = 2): R\n"
      "type Members is (T1 & T2[(U8, Two)])\n"
      "class C\n"
      "  new create() => None\n"
      "  fun @m[Z](x: U8 = 3): (U8, Both) => (x, Both)\n"
      "primitive P\n"
      "  fun f1[X: T1 ref](x: X): (U8, One) => x.m[Wrap[String iso]]()\n"
      "  fun f2[R, X: T2[R] ref](x: X): U8 =>\n"
      "    match x.m[Wrap[String iso]]()\n"
      "    | let p: ((U8, Both) | None) => 1\n"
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
    std::string src =
      "interface Wrap[X]\n"
      "  fun get(): X!\n"
      "interface T1\n"
      "  fun @m[Z](): (U64 | None)\n"
      "interface T2[R]\n"
      "  fun @m[Z](): R\n"
      "class C\n"
      "  new create() => None\n"
      "  fun @m[Z](): " + impl_ret + " => " + impl_body + "\n"
      "class D\n"
      "  new create() => None\n"
      "  fun @m[Z](): " + impl_ret + " => " + impl_body + "\n"
      "primitive P\n"
      "  fun \\noinline\\ f1[X: T1 ref](x: X): (U64 | None) =>\n"
      "    x.m[Wrap[String iso]]()\n"
      "  fun \\noinline\\ f2[R, X: T2[R] ref](x: X): R =>\n"
      "    x.m[Wrap[String iso]]()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f1[(T1 & T2[" + r2 + "])](C)\n"
      "    P.f1[(T1 & T2[" + r2 + "])](D)\n"
      "    P.f2[" + r2 + ", (T1 & T2[" + r2 + "])](C)\n"
      "    P.f2[" + r2 + ", (T1 & T2[" + r2 + "])](D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    assert_defined_function("P$box_f1");
    assert_defined_function("P$box_f2");
    EXPECT_TRUE(has_indirect_call_returning_ptr("P$box_f1"))
      << "Collision refinement corrupted P.f1 pointer call ABI for " << r2;
    EXPECT_TRUE(has_indirect_call_returning_ptr("P$box_f2"))
      << "Collision refinement corrupted P.f2 pointer call ABI for " << r2;
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$m__Wrap_String_iso_ref_o_v");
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

  // Concrete classes met against an intersection of an ephemeral-dependent
  // interface and a provably disjoint interface must drop the classes in all 6
  // member permutations. `T1` has 3 arms so `sort_narrowed_items` meets 2-arm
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

TEST_F(NoAllocLTOTest, NoAllocGeneratedForwardingMethodCases)
{
  // `E[String iso]` is ephemeral-dependent, so static subtype checks do not
  // rule it out of `(T & I)` even when `K2` does not satisfy `E.m`'s `V1`.
  for(const char* e_decl : {"class E is T\n", "class E[X] is T\n"})
  {
    bool generic = (e_decl[7] == '[');
    std::string e_use = generic ? "E[String iso]" : "E";
    SCOPED_TRACE(std::string("trapping forwarding wrapper ") + e_use);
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

  // `D[String iso]` is ephemeral-dependent, so static subtype checks do not
  // rule it out of `(T & I)` despite the incompatible `U32` vs `U8` return.
  for(const char* d_decl : {"class D is T\n", "class D[X] is T\n"})
  {
    bool generic = (d_decl[7] == '[');
    std::string d_use = generic ? "D[String iso]" : "D";
    SCOPED_TRACE(std::string("incompatible return forwarding trap ") + d_use);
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
    check_small_number_in_object();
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
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C0$tag_m_pQmoo__send");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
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
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C0$tag_m_pQmoo__send");
    ASSERT_NE(fn, nullptr);
    EXPECT_TRUE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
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
      EXPECT_TRUE(all_errors_report("a virtual call that can allocate"))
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
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C0$tag_m_pQmoo__send");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocIntersectionBareNarrowerParam)
{
  {
    SCOPED_TRACE("bare wide call (I & T)");
    const char* src =
      "primitive Z\n"
      "interface I\n"
      "  fun @m(a: U128, b: (U32 | Z)): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128, b: U32): (U128 | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | Z), b: (U32 | Z)): (U128 | Z) =>\n"
      "    match b\n"
      "    | let _: U32 => Z\n"
      "    | Z => a\n"
      "    end\n"
      "primitive P\n"
      "  fun f(x: (I & T)): (U128 | Z) =>\n"
      "    x.m(1, Z)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$m_Qoo_v");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("bare mixed narrow and wide call (I & T)");
    const char* src =
      "interface I\n"
      "  fun @m(a: U128, b: (U32 | None)): (U32 | None)\n"
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128, b: U32): (U32 | None)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | None), b: (U32 | None)):\n"
      "    (U32 | None)\n"
      "  =>\n"
      "    b\n"
      "primitive P\n"
      "  fun \\noalloc\\ good(x: (I & T)): (U32 | None) =>\n"
      "    x.m(1, 2)\n"
      "  fun wide(x: (I & T)): (U32 | None) =>\n"
      "    x.m(1, None)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.good(C)\n"
      "    P.wide(C)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn_good = mod->getFunction("C$m_QIo_v");
    auto fn_wide = mod->getFunction("C$m_Qoo_v");
    ASSERT_NE(fn_good, nullptr);
    ASSERT_NE(fn_wide, nullptr);
    EXPECT_TRUE(fn_good->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(fn_wide->hasFnAttribute(PONY_ATTR_NOALLOC));
    check_small_number_in_object();
  }

  {
    SCOPED_TRACE("bare addressof wider (I & T)");
    const char* src =
      "use @ext[None](fn: @{(U128, (U32 | Z)): (U128 | Z)})\n"
      "primitive Z\n"
      "interface I\n"
      "  fun @m(a: U128, b: (U32 | Z)): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128, b: U32): (U128 | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | Z), b: (U32 | Z)): (U128 | Z) =>\n"
      "    match b\n"
      "    | let _: U32 => Z\n"
      "    | Z => a\n"
      "    end\n"
      "primitive P\n"
      "  fun f(x: (I & T)) =>\n"
      "    @ext(addressof x.m)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$m_Qoo_v");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("bare same-representation escaping (I & T)");
    const char* src =
      "primitive Z\n"
      "interface I\n"
      "  fun @m(a: U128, b: (String | Z)): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128, b: String): (U128 | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | Z), b: (String | Z)): (U128 | Z) =>\n"
      "    match b\n"
      "    | let _: String => Z\n"
      "    | Z => a\n"
      "    end\n"
      "primitive P\n"
      "  fun f(x: (I & T)): (U128 | Z) =>\n"
      "    x.m(1, Z)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$m_Qoo_v");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("bare call Pointer[U8] matches Pointer[None]");
    const char* src =
      "primitive Z\n"
      "interface I\n"
      "  fun @m(a: U128, p: Pointer[U8] box): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128, p: Pointer[None] box): (U128 | Z)\n"
      "trait U\n"
      "  fun \\noalloc\\ @m(a: U128, p: Pointer[U8] box): (U128 | Z)\n"
      "class D is U\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | Z), p: Pointer[U8] box):\n"
      "    (U128 | Z)\n"
      "  =>\n"
      "    Z\n"
      "primitive P\n"
      "  fun g[X: I](x: X, p: Pointer[U8] box): (U128 | Z) =>\n"
      "    x.m(1, p)\n"
      "  fun f(x: ((I & T) | U), p: Pointer[U8] box): (U128 | Z) =>\n"
      "    g[((I & T) | U)](x, p)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(D, Pointer[U8])";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("D$m_Qoo_v");
    ASSERT_NE(fn, nullptr);
    EXPECT_TRUE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(bool wide : {true, false})
  {
    SCOPED_TRACE(std::string("bare 9-param (I & T) ") +
      (wide ? "wide" : "narrow"));
    std::string c_body = wide
      ? "    match b\n"
        "    | let _: U32 => Z\n"
        "    | Z => a\n"
        "    end\n"
      : "    Z\n";
    std::string caller = wide
      ? "  fun f(x: (I & T)): (U128 | Z) =>\n"
        "    x.m(1, 2, 3, 4, 5, 6, 7, 8, Z)\n"
      : "  fun \\noalloc\\ f(x: (I & T)): (U128 | Z) =>\n"
        "    x.m(1, 2, 3, 4, 5, 6, 7, 8, 9)\n";
    std::string src =
      "primitive Z\n"
      "interface I\n"
      "  fun @m(a: U128, p2: U32, p3: U32, p4: U32, p5: U32, p6: U32,\n"
      "    p7: U32, p8: U32, b: (U32 | Z)): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128, p2: U32, p3: U32, p4: U32, p5: U32,\n"
      "    p6: U32, p7: U32, p8: U32, b: U32): (U128 | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | Z), p2: U32, p3: U32, p4: U32,\n"
      "    p5: U32, p6: U32, p7: U32, p8: U32, b: (U32 | Z)): (U128 | Z)\n"
      "  =>\n" + c_body +
      "primitive P\n" + caller +
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction(wide
      ? "C$m_QIIIIIIIoo_v" : "C$m_QIIIIIIIIo_v");
    ASSERT_NE(fn, nullptr);
    EXPECT_EQ(fn->hasFnAttribute(PONY_ATTR_NOALLOC), !wide);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(int mode = 0; mode < 6; mode++)
  {
    SCOPED_TRACE(std::string("same-repr promotion (I & T) mode=") +
      std::to_string(mode));
    std::string body;

    switch(mode)
    {
      case 0:
        body = "    P.wide(C)\n    P.good(C)\n";
        break;
      case 1:
        body = "    P.good(C)\n    P.wide(C)\n";
        break;
      case 2:
        body = "    P.addr_wide(C)\n    P.good(C)\n";
        break;
      case 3:
        body = "    P.good(C)\n    P.addr_wide(C)\n";
        break;
      case 4:
        body = "    P.wide(C)\n    P.addr_narrow(C)\n";
        break;
      default:
        body = "    P.addr_narrow(C)\n    P.wide(C)\n";
        break;
    }

    std::string src =
      "use @ext_wide[None](fn: @{(U128, (String | Z)): (String | Z)})\n"
      "use @ext_narrow[None](fn: @{(U128, String): (String | Z)})\n"
      "primitive Z\n"
      "interface I\n"
      "  fun @m(a: U128, b: (String | Z)): (String | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128, b: String): (String | Z)\n"
      "trait U\n"
      "  fun \\noalloc\\ @m(a: U128, b: String): (String | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | Z), b: (String | Z)): (String | Z) =>\n"
      "    b\n"
      "primitive P\n"
      "  fun wide(x: (I & T)): (String | Z) =>\n"
      "    x.m(1, Z)\n"
      "  fun \\noalloc\\ good(x: (I & T)): (String | Z) =>\n"
      "    x.m(1, \"hi\")\n"
      "  fun addr_wide(x: (I & T)) =>\n"
      "    @ext_wide(addressof x.m)\n"
      "  fun addr_narrow(x: ((T & I) | U)) =>\n"
      "    @ext_narrow(addressof x.m)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + body;

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$m_Qoo_v");
    ASSERT_NE(fn, nullptr);
    EXPECT_TRUE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("tuple-stored union parameter (I & T)");
    const char* src =
      "primitive Z\n"
      "class Holder\n"
      "  new ref create() => None\n"
      "  new tag make_tag() => None\n"
      "interface I\n"
      "  fun @m(a: U128, b: ((U8 | Z), (Holder ref | Holder tag))):\n"
      "    (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128,\n"
      "    b: (((U8 | Z), Holder ref) | (U8, Holder tag))): (U128 | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | Z),\n"
      "    b: ((U8 | Z), (Holder ref | Holder tag))): (U128 | Z)\n"
      "  =>\n"
      "    a\n"
      "primitive P\n"
      "  fun f(x: (I & T), h: Holder tag): (U128 | Z) =>\n"
      "    x.m(1, (Z, h))\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C, Holder.make_tag())";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("capability-erased numeric union addressof");
    const char* src =
      "use @ext[None](fn: @{(U128, (U8 tag | U8 val)): (U128 | Z)})\n"
      "primitive Z\n"
      "interface I\n"
      "  fun @m(a: U128, b: (U8 tag | U8 val)): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128, b: U8 val): (U128 | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | Z), b: (U8 tag | U8 val)):\n"
      "    (U128 | Z)\n"
      "  =>\n"
      "    a\n"
      "primitive P\n"
      "  fun f(x: (I & T)) =>\n"
      "    @ext(addressof x.m)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("bare union-of-isect negative ((I & T) | U)");
    const char* src =
      "primitive Z\n"
      "interface I\n"
      "  fun @m(a: U128, b: (String | Z)): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128, b: String): (U128 | Z)\n"
      "trait U\n"
      "  fun \\noalloc\\ @m(a: U128, b: (String | Z)): (U128 | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | Z), b: (String | Z)): (U128 | Z) =>\n"
      "    a\n"
      "class D is U\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U128, b: (String | Z)): (U128 | Z) =>\n"
      "    Z\n"
      "primitive P\n"
      "  fun f(x: ((I & T) | U)): (U128 | Z) =>\n"
      "    x.m(1, Z)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* recv : {"((I & T) | U)", "((T & I) | U)"})
  {
    SCOPED_TRACE(std::string("bare union-of-isect positive ") + recv);
    std::string src =
      "interface I\n"
      "  fun @m(a: U128, b: (String | None)): (String | None)\n"
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128, b: String): (String | None)\n"
      "trait U\n"
      "  fun \\noalloc\\ @m(a: U128, b: (String | None)): (String | None)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | None), b: (String | None)):\n"
      "    (String | None)\n"
      "  =>\n"
      "    b\n"
      "class D is U\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U128, b: (String | None)): (String | None) =>\n"
      "    b\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + std::string(recv) + "): (String | None) =>\n"
      "    x.m(1, \"hi\")\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocIntersectionNonBareNarrowerParam)
{
  for(const char* narrow_b : {"U32", "String"})
  {
    std::string b_ty(narrow_b);
    std::string wide_b = "(" + b_ty + " | Z)";
    SCOPED_TRACE("non-bare wide call (I & T) " + b_ty);
    std::string src =
      "primitive Z\n"
      "interface I\n"
      "  fun box m(a: U128, b: " + wide_b + "): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(a: U128, b: " + b_ty + "): (U128 | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | Z), b: " + wide_b + "):\n"
      "    (U128 | Z)\n"
      "  =>\n"
      "    match b\n"
      "    | let _: " + b_ty + " => Z\n"
      "    | Z => a\n"
      "    end\n"
      "primitive P\n"
      "  fun f(x: (I & T)): (U128 | Z) =>\n"
      "    x.m(1, Z)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$box_m_Qoo");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* narrow_b : {"U32", "String"})
  {
    std::string b_ty(narrow_b);
    std::string wide_b = "(" + b_ty + " | Z)";
    SCOPED_TRACE("non-bare addressof wider (I & T) " + b_ty);
    std::string src =
      "use @ext[None](fn: @{((I & T), U128, " + wide_b + "): (U128 | Z)})\n"
      "primitive Z\n"
      "interface I\n"
      "  fun box m(a: U128, b: " + wide_b + "): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(a: U128, b: " + b_ty + "): (U128 | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | Z), b: " + wide_b + "):\n"
      "    (U128 | Z)\n"
      "  =>\n"
      "    match b\n"
      "    | let _: " + b_ty + " => Z\n"
      "    | Z => a\n"
      "    end\n"
      "primitive P\n"
      "  fun f(x: (I & T)) =>\n"
      "    @ext(addressof x.m)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    auto fn_box = mod->getFunction("C$box_m_Qoo");
    auto fn_ref = mod->getFunction("C$ref_m_Qoo");
    ASSERT_NE(fn_box, nullptr);
    ASSERT_NE(fn_ref, nullptr);
    EXPECT_FALSE(fn_box->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(fn_ref->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("non-bare addressof forwarding wider ((I2 & T) | U)");
    const char* src =
      "use @ext[None](\n"
      "  fn: @{(((I2 & T) | U), U128, U32, (String | Z)): (U128 | Z)})\n"
      "primitive Z\n"
      "interface I2\n"
      "  fun box m(k: U128, a: U32, b: (String | Z)): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(k: U128, a: (U32 | Z), b: String): (U128 | Z)\n"
      "trait U\n"
      "  fun \\noalloc\\ box m(k: U128, a: U32,\n"
      "    b: (String | Z)): (U128 | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box m(k: (U128 | Z), a: (U32 | Z),\n"
      "    b: (String | Z)): (U128 | Z)\n"
      "  =>\n"
      "    match b\n"
      "    | let _: String => Z\n"
      "    | Z => k\n"
      "    end\n"
      "class D is U\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box m(k: U128, a: (U32 | Z),\n"
      "    b: (String | Z)): (U128 | Z)\n"
      "  =>\n"
      "    Z\n"
      "primitive P\n"
      "  fun f(x: ((I2 & T) | U)) =>\n"
      "    @ext(addressof x.m)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn_fp = mod->getFunction("C$ref_m_QIoo");
    ASSERT_NE(fn_fp, nullptr);
    EXPECT_FALSE(fn_fp->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("type alias member inside intersection (I & AliasT)");
    const char* src =
      "primitive Z\n"
      "interface I\n"
      "  fun box m(a: U128, b: (String | Z)): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(a: U128, b: String): (U128 | Z)\n"
      "type AliasT is T\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | Z), b: (String | Z)): (U128 | Z) =>\n"
      "    match b\n"
      "    | let _: String => Z\n"
      "    | Z => a\n"
      "    end\n"
      "primitive P\n"
      "  fun f(x: (I & AliasT)): (U128 | Z) =>\n"
      "    x.m(1, Z)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$box_m_Qoo");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* recv : {"(I & ParentT)", "(I & SubT)"})
  {
    SCOPED_TRACE(std::string("non-bare sub-trait wide call ") + recv);
    std::string src =
      "primitive Z\n"
      "interface I\n"
      "  fun box m(a: U128, b: (String | Z)): (U128 | Z)\n"
      "trait ParentT\n"
      "  fun \\noalloc\\ box m(a: U128, b: String): (U128 | Z)\n"
      "trait SubT is ParentT\n"
      "class C is SubT\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | Z), b: (String | Z)): (U128 | Z) =>\n"
      "    match b\n"
      "    | let _: String => Z\n"
      "    | Z => a\n"
      "    end\n"
      "primitive P\n"
      "  fun f(x: " + std::string(recv) + "): (U128 | Z) =>\n"
      "    x.m(1, Z)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$box_m_Qoo");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(bool bare : {false, true})
  {
    for(int mode = 0; mode < 4; mode++)
    {
      SCOPED_TRACE(std::string("wide call and direct trait call ") +
        (bare ? "bare " : "non-bare ") + "mode=" + std::to_string(mode));
      std::string at = bare ? "@" : "box ";
      std::string ext_sig = bare
        ? "@{(U128, (String | Z)): (String | Z)}"
        : "@{((I & T), U128, (String | Z)): (String | Z)}";
      std::string calls;

      switch(mode)
      {
        case 0:
          calls = "    P.wide(C)\n    P.direct(C)\n";
          break;
        case 1:
          calls = "    P.direct(C)\n    P.wide(C)\n";
          break;
        case 2:
          calls = "    P.addr_wide(C)\n    P.direct(C)\n";
          break;
        default:
          calls = "    P.direct(C)\n    P.addr_wide(C)\n";
          break;
      }

      std::string src =
        "use @ext[None](fn: " + ext_sig + ")\n"
        "primitive Z\n"
        "interface I\n"
        "  fun " + at + "m(a: U128, b: (String | Z)): (String | Z)\n"
        "trait T\n"
        "  fun \\noalloc\\ " + at + "m(a: U128, b: String): (String | Z)\n"
        "class C is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ " + at +
          "m(a: (U128 | Z), b: (String | Z)): (String | Z) =>\n"
        "    b\n"
        "primitive P\n"
        "  fun wide(x: (I & T)): (String | Z) =>\n"
        "    x.m(1, Z)\n"
        "  fun addr_wide(x: (I & T)) =>\n"
        "    @ext(addressof x.m)\n"
        "  fun \\noalloc\\ direct(x: T): (String | Z) =>\n"
        "    x.m(1, \"hi\")\n"
        "actor Main\n"
        "  new create(env: Env) =>\n" + calls;

      opt.release = true;
      TEST_COMPILE(src.c_str());
      auto mod = llvm::unwrap(compile->module);
      auto fn = mod->getFunction(bare ? "C$m_Qoo_v" : "C$box_m_Qoo");
      ASSERT_NE(fn, nullptr);
      EXPECT_TRUE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }
  }

  for(const char* type : {"((I & T) | U)", "(U | (I & T))"})
  {
    SCOPED_TRACE(std::string("capability-erased numeric union ") + type);
    std::string src =
      "primitive Z\n"
      "interface I\n"
      "  fun m(a: U128, b: (U8 tag | U8 val)): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ m(a: U128, b: U8 val): (U128 | Z)\n"
      "trait U\n"
      "  fun \\noalloc\\ m(a: U128, b: (U8 tag | U8 val)): (U128 | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: (U128 | Z), b: (U8 tag | U8 val)):\n"
      "    (U128 | Z)\n"
      "  =>\n"
      "    a\n"
      "class D is U\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: U128, b: (U8 tag | U8 val)): (U128 | Z) =>\n"
      "    Z\n"
      "primitive P\n"
      "  fun f(x: " + std::string(type) + ", b: (U8 tag | U8 val)):\n"
      "    (U128 | Z)\n"
      "  =>\n"
      "    x.m(1, b)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let b: (U8 tag | U8 val) = U8(1)\n"
      "    P.f(C, b)\n"
      "    P.f(D, b)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* type : {"((I & T) | U)", "(U | (I & T))"})
  {
    SCOPED_TRACE(std::string("ordinary union with isect ") + type);
    std::string src =
      "primitive Z\n"
      "interface I\n"
      "  fun m(a: U128, b: (U32 | Z)): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ m(a: U128, b: U32): (U128 | Z)\n"
      "trait U\n"
      "  fun \\noalloc\\ m(a: U128, b: (U32 | Z)): (U128 | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: (U128 | Z), b: (U32 | Z)): (U128 | Z) =>\n"
      "    match b\n"
      "    | let _: U32 => Z\n"
      "    | Z => a\n"
      "    end\n"
      "class D is U\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: U128, b: (U32 | Z)): (U128 | Z) =>\n"
      "    Z\n"
      "primitive P\n"
      "  fun f(x: " + std::string(type) + "): (U128 | Z) =>\n"
      "    x.m(1, Z)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* recv : {"(T & I)", "((T & I) | U)", "(U | (T & I))"})
  {
    SCOPED_TRACE(std::string("non-bare reverse-order narrow call ") + recv);
    bool is_union = std::string(recv) != "(T & I)";
    std::string main_calls = is_union ? "    P.f(C)\n    P.f(D)" : "    P.f(C)";
    std::string src =
      "primitive Z\n"
      "interface I\n"
      "  fun box m(a: U128, b: (U32 | Z)): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(a: U128, b: U32): (U128 | Z)\n"
      "trait U\n"
      "  fun \\noalloc\\ box m(a: U128, b: (U32 | Z)): (U128 | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | Z), b: (U32 | Z)): (U128 | Z) =>\n"
      "    match b\n"
      "    | let _: U32 => Z\n"
      "    | Z => a\n"
      "    end\n"
      "class D is U\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box m(a: U128, b: (U32 | Z)): (U128 | Z) =>\n"
      "    Z\n"
      "primitive P\n"
      "  fun f(x: " + std::string(recv) + "): (U128 | Z) =>\n"
      "    x.m(1, 2)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + main_calls;

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$box_m_Qoo");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* recv : {"(TagOnly & T)", "(T & TagOnly)", "(I & T)",
    "(T & I)"})
  {
    SCOPED_TRACE(std::string("standalone non-bare positive ") + recv);
    std::string src =
      "interface TagOnly\n"
      "interface I\n"
      "  fun box m(a: U128, b: U32): U32\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(a: U128, b: U32): U32\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | None), b: U32): U32 => 1\n"
      "class D is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | None), b: U32): U32 => 2\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + std::string(recv) + "): U32 =>\n"
      "    x.m(1, 2)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("non-bare addressof positive promotion on ((T & I) | U)");
    const char* src =
      "use @ext[None](fn: @{(((T & I) | U), U128, U32): (U128 | Z)})\n"
      "primitive Z\n"
      "interface I\n"
      "  fun box m(a: U128, b: (U32 | Z)): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(a: U128, b: U32): (U128 | Z)\n"
      "trait U\n"
      "  fun \\noalloc\\ box m(a: U128, b: U32): (U128 | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | Z), b: (U32 | Z)): (U128 | Z) =>\n"
      "    Z\n"
      "class D is U\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box m(a: U128, b: (U32 | Z)): (U128 | Z) =>\n"
      "    Z\n"
      "primitive P\n"
      "  fun f(x: ((T & I) | U)) =>\n"
      "    @ext(addressof x.m)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn_fp = mod->getFunction("C$ref_m_QIo");
    ASSERT_NE(fn_fp, nullptr);
    EXPECT_EQ(fn_fp->hasFnAttribute(PONY_ATTR_NOALLOC),
      !target_is_ilp32(opt.triple));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("non-bare addressof positive promotion String ((T & I) | U)");
    const char* src =
      "use @ext[None](fn: @{(((T & I) | U), U128, U128, String): U32})\n"
      "primitive Z\n"
      "interface I\n"
      "  fun box m(k: U128, a: (U128 | Z), b: (String | Z)): U32\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(k: U128, a: U128, b: String): U32\n"
      "trait U\n"
      "  fun \\noalloc\\ box m(k: U128, a: U128, b: String): U32\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box m(k: (U128 | Z), a: (U128 | Z),\n"
      "    b: (String | Z)): U32\n"
      "  =>\n"
      "    1\n"
      "primitive P\n"
      "  fun f(x: ((T & I) | U)) =>\n"
      "    @ext(addressof x.m)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn_fp = mod->getFunction("C$ref_m_QQoI");
    ASSERT_NE(fn_fp, nullptr);
    EXPECT_TRUE(fn_fp->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocIntersectionViewpointAndCapVariants)
{
  {
    SCOPED_TRACE("ordinary union with I fun ref / trn / iso / box / be");
    for(const char* recv : {
      "((I ref & T ref) | U ref)",
      "((I ref & T ref) | U val)",
      "((I box & T box) | U box)"})
    {
      SCOPED_TRACE(std::string("I fun ref on ") + recv);
      std::string src =
        "primitive Z\n"
        "interface I\n"
        "  fun ref m(a: U128, b: (U32 | Z)): (U128 | Z)\n"
        "trait T\n"
        "  fun \\noalloc\\ box m(a: U128, b: U32): (U128 | Z)\n"
        "trait U\n"
        "  fun \\noalloc\\ box m(a: U128, b: (U32 | Z)): (U128 | Z)\n"
        "class C is T\n"
        "  new ref create() => None\n"
        "  fun \\noalloc\\ box m(a: (U128 | Z), b: (U32 | Z)): (U128 | Z) =>\n"
        "    match b\n"
        "    | let _: U32 => Z\n"
        "    | Z => a\n"
        "    end\n"
        "class D is U\n"
        "  new val create() => None\n"
        "  new ref make_ref() => None\n"
        "  fun \\noalloc\\ box m(a: U128, b: (U32 | Z)): (U128 | Z) =>\n"
        "    Z\n"
        "primitive P\n"
        "  fun f(x: " + std::string(recv) + "): (U128 | Z) =>\n"
        "    x.m(1, 2)\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    let c: C ref = C\n"
        "    let d: D ref = D.make_ref()\n"
        "    let dv: D val = D\n"
        "    P.f(c)\n";

      if(std::string(recv) == "((I ref & T ref) | U val)")
        src += "    P.f(dv)\n";
      else
        src += "    P.f(d)\n";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      auto mod = llvm::unwrap(compile->module);
      auto fn = mod->getFunction("C$box_m_Qoo");
      ASSERT_NE(fn, nullptr);
      EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }

    for(const char* i_cap : {"trn", "ref"})
    {
      SCOPED_TRACE(std::string("trn union with I fun ") + i_cap);
      std::string call = (std::string(i_cap) == "trn")
        ? "(consume x).m(1, Z)" : "x.m(1, 2)";
      std::string src =
        "primitive Z\n"
        "interface I\n"
        "  fun " + std::string(i_cap) +
          " m(a: U128, b: (U32 | Z)): (U128 | Z)\n"
        "trait T\n"
        "  fun \\noalloc\\ box m(a: U128, b: U32): (U128 | Z)\n"
        "trait U\n"
        "  fun \\noalloc\\ box m(a: U128, b: (U32 | Z)): (U128 | Z)\n"
        "class C is T\n"
        "  new trn create() => None\n"
        "  fun \\noalloc\\ box m(a: (U128 | Z), b: (U32 | Z)): (U128 | Z) =>\n"
        "    match b\n"
        "    | let _: U32 => Z\n"
        "    | Z => a\n"
        "    end\n"
        "class D is U\n"
        "  new trn create() => None\n"
        "  fun \\noalloc\\ box m(a: U128, b: (U32 | Z)): (U128 | Z) =>\n"
        "    Z\n"
        "primitive P\n"
        "  fun f(x: ((I trn & T trn) | U trn)): (U128 | Z) =>\n"
        "    " + call + "\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.f(C)\n"
        "    P.f(D)";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      auto mod = llvm::unwrap(compile->module);
      auto fn = mod->getFunction(
        (std::string(i_cap) == "trn") ? "C$ref_m_Qoo" : "C$box_m_Qoo");
      ASSERT_NE(fn, nullptr);
      EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }

    for(const char* i_cap : {"box", "ref"})
    {
      SCOPED_TRACE(std::string("iso union with I fun ") + i_cap);
      std::string src =
        "primitive Z\n"
        "interface I\n"
        "  fun " + std::string(i_cap) +
          " m(a: U128, b: (U32 | Z)): (U128 | Z)\n"
        "trait T\n"
        "  fun \\noalloc\\ box m(a: U128, b: U32): (U128 | Z)\n"
        "trait U\n"
        "  fun \\noalloc\\ box m(a: U128, b: (U32 | Z)): (U128 | Z)\n"
        "class C is T\n"
        "  new iso create() => None\n"
        "  fun \\noalloc\\ box m(a: (U128 | Z), b: (U32 | Z)): (U128 | Z) =>\n"
        "    match b\n"
        "    | let _: U32 => Z\n"
        "    | Z => a\n"
        "    end\n"
        "class D is U\n"
        "  new iso create() => None\n"
        "  fun \\noalloc\\ box m(a: U128, b: (U32 | Z)): (U128 | Z) =>\n"
        "    Z\n"
        "primitive P\n"
        "  fun f(x: ((I iso & T iso) | U iso)): (U128 | Z) =>\n"
        "    x.m(1, 2)\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.f(C)\n"
        "    P.f(D)";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      auto mod = llvm::unwrap(compile->module);
      auto fn = mod->getFunction("C$box_m_Qoo");
      ASSERT_NE(fn, nullptr);
      EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }

    {
      SCOPED_TRACE("iso union ((I iso & T iso) | U iso) I fun iso T fun tag");
      const char* src =
        "primitive Z\n"
        "interface I\n"
        "  fun iso m(a: U128, b: (U32 | Z)): (U128 | Z)\n"
        "trait T\n"
        "  fun \\noalloc\\ tag m(a: U128, b: U32): (U128 | Z)\n"
        "trait U\n"
        "  fun \\noalloc\\ iso m(a: U128, b: (U32 | Z)): (U128 | Z)\n"
        "class C is T\n"
        "  new iso create() => None\n"
        "  fun \\noalloc\\ tag m(a: (U128 | Z), b: (U32 | Z)): (U128 | Z) =>\n"
        "    a\n"
        "class D is U\n"
        "  new iso create() => None\n"
        "  fun \\noalloc\\ iso m(a: U128, b: (U32 | Z)): (U128 | Z) =>\n"
        "    Z\n"
        "primitive P\n"
        "  fun f(x: ((I iso & T iso) | U iso)): (U128 | Z) =>\n"
        "    (consume x).m(1, Z)\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.f(C)\n"
        "    P.f(D)";

      opt.release = true;
      TEST_COMPILE(src);
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }

    {
      SCOPED_TRACE("ordinary union with I declaring be m");
      const char* src =
        "primitive Z\n"
        "class Holder\n"
        "  var v: (U128 | None) = None\n"
        "  new iso create() => None\n"
        "interface I\n"
        "  be m(a: U128, b: (U32 | None), h: Holder iso)\n"
        "trait T\n"
        "  fun \\noalloc\\ tag m(a: U128, b: U32, h: Holder iso): None\n"
        "trait U\n"
        "  fun \\noalloc\\ tag m(a: U128, b: (U32 | None),\n"
        "    h: Holder iso): None\n"
        "class C is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ tag m(a: (U128 | None), b: (U32 | None),\n"
        "    h: Holder iso): None\n"
        "  =>\n"
        "    while true do h.v = a end\n"
        "class D is U\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ tag m(a: U128, b: (U32 | None),\n"
        "    h: Holder iso): None\n"
        "  =>\n"
        "    while true do Z end\n"
        "primitive P\n"
        "  fun f(x: ((I tag & T tag) | U tag), h: Holder iso) =>\n"
        "    x.m(1, None, consume h)\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.f(C, Holder)\n"
        "    P.f(D, Holder)";

      opt.release = true;
      TEST_COMPILE(src);
      auto mod = llvm::unwrap(compile->module);
      auto fn = mod->getFunction("C$tag_m_pQppomoo__send");
      ASSERT_NE(fn, nullptr);
      EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }
  }

  {
    SCOPED_TRACE("this-> negative case on ((I ref & T ref) | U ref)");
    const char* src =
      "primitive Z\n"
      "class Holder\n"
      "  new ref create() => None\n"
      "  new val make_val() => None\n"
      "interface I\n"
      "  fun box m(a: U128, h: this->Holder ref): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(a: U128, h: Holder val): (U128 | Z)\n"
      "trait U\n"
      "  fun \\noalloc\\ box m(a: U128, h: Holder box): (U128 | Z)\n"
      "class C is T\n"
      "  new ref create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | Z), h: Holder box): (U128 | Z) =>\n"
      "    a\n"
      "class D is U\n"
      "  new ref create() => None\n"
      "  fun \\noalloc\\ box m(a: U128, h: Holder box): (U128 | Z) =>\n"
      "    Z\n"
      "primitive P\n"
      "  fun f(x: ((I ref & T ref) | U ref), h: Holder ref): (U128 | Z) =>\n"
      "    x.m(1, h)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C, Holder)\n"
      "    P.f(D, Holder)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("this-> open-union generic negative ((I ref & T ref) | Y)");
    const char* src =
      "primitive Z\n"
      "class Holder\n"
      "  new ref create() => None\n"
      "interface Consumer[A: Holder #any]\n"
      "  fun box take(h: A)\n"
      "class TakeVal\n"
      "  new box create() => None\n"
      "  fun box take(h: Holder val) => None\n"
      "interface I\n"
      "  fun box m(a: U128, c: Consumer[Holder val] box): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(a: U128, c: Consumer[this->Holder ref] box):\n"
      "    (U128 | Z)\n"
      "trait U\n"
      "  fun \\noalloc\\ box m(a: U128, c: Consumer[Holder val] box):\n"
      "    (U128 | Z)\n"
      "class C is T\n"
      "  new ref create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | Z),\n"
      "    c: (Consumer[this->Holder ref] box | Consumer[Holder val] box)):\n"
      "    (U128 | Z)\n"
      "  =>\n"
      "    a\n"
      "class D is U\n"
      "  new val create() => None\n"
      "  fun \\noalloc\\ box m(a: U128, c: Consumer[Holder val] box):\n"
      "    (U128 | Z)\n"
      "  =>\n"
      "    Z\n"
      "primitive P\n"
      "  fun f[Y: U #read](x: ((I ref & T ref) | Y),\n"
      "    c: Consumer[Holder val] box): (U128 | Z)\n"
      "  =>\n"
      "    x.m(1, c)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let tv: TakeVal box = TakeVal\n"
      "    P.f[U val](C, tv)\n"
      "    P.f[U val](D, tv)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("this-> per-leaf cap check on ((I ref & T ref) | U val)");
    const char* src =
      "primitive Z\n"
      "class Holder\n"
      "  new val create() => None\n"
      "interface I\n"
      "  fun box m(a: U128, h: Holder box): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(a: U128, h: this->Holder ref): (U128 | Z)\n"
      "trait U\n"
      "  fun \\noalloc\\ box m(a: U128, h: this->Holder ref): (U128 | Z)\n"
      "class C is T\n"
      "  new ref create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | Z), h: Holder box): (U128 | Z) =>\n"
      "    a\n"
      "class D is U\n"
      "  new val create() => None\n"
      "  fun \\noalloc\\ box m(a: U128, h: Holder box): (U128 | Z) =>\n"
      "    Z\n"
      "primitive P\n"
      "  fun f(x: ((I ref & T ref) | U val), h: Holder val): (U128 | Z) =>\n"
      "    x.m(1, h)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let hv: Holder val = Holder\n"
      "    P.f(C, hv)\n"
      "    P.f(D, hv)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$box_m_Qoo");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* recv :
    {"((TagOnly ref & T ref) | U ref)", "((I ref & T ref) | U ref)"})
  {
    for(const char* u_param : {"Holder box", "this->Holder ref"})
    {
      SCOPED_TRACE(std::string("this-> positive ") + recv + " u=" + u_param);
      std::string src =
        "class Holder\n"
        "  new ref create() => None\n"
        "interface TagOnly\n"
        "interface I\n"
        "  fun box m(a: U128, h: this->Holder ref): U32\n"
        "trait T\n"
        "  fun \\noalloc\\ box m(a: U128, h: this->Holder ref): U32\n"
        "trait U\n"
        "  fun \\noalloc\\ box m(a: U128, h: " + std::string(u_param) +
          "): U32\n"
        "class C is T\n"
        "  new ref create() => None\n"
        "  fun \\noalloc\\ box m(a: (U128 | None), h: Holder box): U32 => 1\n"
        "class D is U\n"
        "  new ref create() => None\n"
        "  fun \\noalloc\\ box m(a: U128, h: Holder box): U32 => 2\n"
        "primitive P\n"
        "  fun \\noalloc\\ f(x: " + std::string(recv) +
          ", h: Holder ref): U32 =>\n"
        "    x.m(1, h)\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.f(C, Holder)\n"
        "    P.f(D, Holder)";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }
  }

  for(const char* recv : {"((TagOnly & T) | U)", "(U | (TagOnly & T))"})
  {
    SCOPED_TRACE(std::string("interface intersection param ") + recv);
    std::string src =
      "interface TagOnly\n"
      "interface IArg1\n"
      "  fun a1(): U32\n"
      "interface IArg2\n"
      "  fun a2(): U32\n"
      "class Arg\n"
      "  new create() => None\n"
      "  fun a1(): U32 => 1\n"
      "  fun a2(): U32 => 2\n"
      "trait T\n"
      "  fun \\noalloc\\ m(a: U128, b: IArg1): U32\n"
      "trait U\n"
      "  fun \\noalloc\\ m(a: U128, b: (IArg1 & IArg2)): U32\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: (U128 | None), b: IArg1): U32 => 1\n"
      "class D is U\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: U128, b: (IArg1 & IArg2)): U32 => 2\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + std::string(recv) + ", b: Arg): U32 =>\n"
      "    x.m(1, b)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C, Arg)\n"
      "    P.f(D, Arg)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* recv : {"((TagOnly & T) | U)", "(U | (TagOnly & T))"})
  {
    for(const char* t_cap : {"ref", "iso"})
    {
      SCOPED_TRACE(std::string("capability subtype ") + recv + " T=" + t_cap);
      std::string src =
        "interface TagOnly\n"
        "class Holder\n"
        "  new ref create() => None\n"
        "trait T\n"
        "  fun \\noalloc\\ m(a: U128, h: Holder " + std::string(t_cap) +
          "): U32\n"
        "trait U\n"
        "  fun \\noalloc\\ m(a: U128, h: Holder iso): U32\n"
        "class C is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ m(a: (U128 | None), h: Holder " +
          std::string(t_cap) + "): U32 => 1\n"
        "class D is U\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ m(a: U128, h: Holder iso): U32 => 2\n"
        "primitive P\n"
        "  fun \\noalloc\\ f(x: " + std::string(recv) +
          ", h: Holder iso): U32 =>\n"
        "    x.m(1, consume h)\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.f(C, recover iso Holder end)\n"
        "    P.f(D, recover iso Holder end)";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }
  }

  for(const char* recv : {"((I & T) | U)", "(U | (I & T))"})
  {
    SCOPED_TRACE(std::string("union arm rescues wider isect member ") + recv);
    std::string src =
      "class Holder\n"
      "  new ref create() => None\n"
      "interface I\n"
      "  fun m(a: U128, h: Holder box): U32\n"
      "trait T\n"
      "  fun \\noalloc\\ m(a: U128, h: Holder ref): U32\n"
      "trait U\n"
      "  fun \\noalloc\\ m(a: U128, h: Holder iso): U32\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: (U128 | None), h: Holder box): U32 => 1\n"
      "class D is U\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: U128, h: Holder iso): U32 => 2\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + std::string(recv) +
        ", h: Holder iso): U32 =>\n"
      "    x.m(1, consume h)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C, recover iso Holder end)\n"
      "    P.f(D, recover iso Holder end)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* recv : {"(IT | U)", "(U | IT)"})
  {
    for(bool wide : {true, false})
    {
      SCOPED_TRACE(std::string("type alias in union ") + recv +
        (wide ? " wide" : " narrow"));
      std::string i_b = wide ? "(String | Z)" : "String";
      std::string c_body = wide
        ? "    match b\n"
          "    | let _: String => Z\n"
          "    | Z => a\n"
          "    end\n"
        : "    Z\n";
      std::string caller = wide
        ? "  fun f(x: " + std::string(recv) + "): (U128 | Z) =>\n"
          "    x.m(1, Z)\n"
        : "  fun \\noalloc\\ f(x: " + std::string(recv) + "): (U128 | Z) =>\n"
          "    x.m(1, \"hi\")\n";
      std::string src =
        "primitive Z\n"
        "interface I\n"
        "  fun m(a: U128, b: " + i_b + "): (U128 | Z)\n"
        "trait T\n"
        "  fun \\noalloc\\ m(a: U128, b: String): (U128 | Z)\n"
        "trait U\n"
        "  fun \\noalloc\\ m(a: U128, b: (String | Z)): (U128 | Z)\n"
        "type IT is (I & T)\n"
        "class C is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ m(a: (U128 | Z), b: (String | Z)): (U128 | Z) =>\n" +
          c_body +
        "class D is U\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ m(a: U128, b: (String | Z)): (U128 | Z) =>\n"
        "    Z\n"
        "primitive P\n" + caller +
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.f(C)\n"
        "    P.f(D)";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }
  }

  for(bool wide : {true, false})
  {
    SCOPED_TRACE(std::string("iftype in ((I[A] & T[String]) | U) ") +
      (wide ? "wide" : "narrow"));
    std::string c_body = wide
      ? "    match b\n"
        "    | let _: String => Z\n"
        "    | Z => a\n"
        "    end\n"
      : "    Z\n";
    std::string caller = wide
      ? "  fun f(x: ((I[Z] & T[String]) | U)): (U128 | Z) =>\n"
        "    x.m(1, Z)\n"
      : "  fun \\noalloc\\ f(x: ((I[String] & T[String]) | U)): (U128 | Z) =>\n"
        "    x.m(1, \"hi\")\n";
    std::string src =
      "primitive Z\n"
      "interface I[A: Any val]\n"
      "  fun m(a: U128, b: String): (U128 | Z) iftype A <: String\n"
      "  fun m(a: U128, b: (String | A)): (U128 | Z)\n"
      "trait T[A: Any val]\n"
      "  fun \\noalloc\\ m(a: U128, b: String): (U128 | Z) iftype A <: String\n"
      "  fun m(a: U128, b: (String | A)): (U128 | Z)\n"
      "trait U\n"
      "  fun \\noalloc\\ m(a: U128, b: (String | Z)): (U128 | Z)\n"
      "class C is T[String]\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: (U128 | Z), b: (String | Z)): (U128 | Z) =>\n" +
        c_body +
      "class D is U\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: U128, b: (String | Z)): (U128 | Z) =>\n"
      "    Z\n"
      "primitive P\n" + caller +
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$box_m_Qoo");
    ASSERT_NE(fn, nullptr);
    EXPECT_EQ(fn->hasFnAttribute(PONY_ATTR_NOALLOC), !wide);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(bool three_member : {false, true})
  {
    SCOPED_TRACE(std::string(
      "generic method typearg rejected by wider I three_member=") +
      (three_member ? "true" : "false"));
    std::string recv = three_member ? "((I & J & T) | U)" : "((I & T) | U)";
    std::string src =
      "primitive Z\n"
      "interface I\n"
      "  fun m[A: U8](a: U128, b: (String | Z)): (U128 | Z)\n"
      "interface J\n"
      "  fun m[A: Any val](a: U128, b: String): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ m[A: Any val](a: U128, b: String): (U128 | Z)\n"
      "trait U\n"
      "  fun \\noalloc\\ m[A: Any val](a: U128, b: (String | Z)): (U128 | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m[A: Any val](a: (U128 | Z), b: (String | Z)):\n"
      "    (U128 | Z)\n"
      "  =>\n"
      "    Z\n"
      "class D is U\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m[A: Any val](a: U128, b: (String | Z)):\n"
      "    (U128 | Z)\n"
      "  =>\n"
      "    Z\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + recv + "): (U128 | Z) =>\n"
      "    x.m[U32](1, \"hi\")\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$box_m__U32_val_Qoo");
    ASSERT_NE(fn, nullptr);
    EXPECT_TRUE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(bool three_member : {false, true})
  {
    SCOPED_TRACE(std::string(
      "wider I typearg-count mismatch three_member=") +
      (three_member ? "true" : "false"));
    std::string recv = three_member ? "((I & J & T) | U)" : "((I & T) | U)";
    std::string src =
      "primitive Z\n"
      "interface I\n"
      "  fun m[A: Any val, B: Any val](a: U128, b: (String | Z)): (U128 | Z)\n"
      "interface J\n"
      "  fun m[A: Any val](a: U128, b: String): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ m[A: Any val](a: U128, b: String): (U128 | Z)\n"
      "trait U\n"
      "  fun \\noalloc\\ m[A: Any val](a: U128, b: (String | Z)): (U128 | Z)\n"
      "class D is U\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m[A: Any val](a: (U128 | Z), b: (String | Z)):\n"
      "    (U128 | Z)\n"
      "  =>\n"
      "    Z\n"
      "class E is U\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m[A: Any val](a: (U128 | Z), b: (String | Z)):\n"
      "    (U128 | Z)\n"
      "  =>\n"
      "    Z\n"
      "primitive P\n"
      "  fun \\noalloc\\ g[X: (T | U)](x: X): (U128 | Z) =>\n"
      "    x.m[U32](1, \"hi\")\n"
      "  fun \\noalloc\\ f(x: " + recv + "): (U128 | Z) =>\n"
      "    g[" + recv + "](x)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(D)\n"
      "    P.f(E)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("D$box_m__U32_val_Qoo");
    ASSERT_NE(fn, nullptr);
    EXPECT_TRUE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(bool fewer : {false, true})
  for(bool three_member : {false, true})
  {
    std::string recv = three_member ? "((I & J & T) | U)" : "((I & T) | U)";
    SCOPED_TRACE("wider I param-count mismatch in " + recv + " " +
      (fewer ? "fewer" : "more"));
    std::string i_sig = fewer
      ? "  fun m(a: U128): (U128 | Z)\n"
      : "  fun m(a: U128, b: (String | Z), c: U32): (U128 | Z)\n";
    std::string j_decl = three_member
      ? "interface J\n  fun box tag_j(): U32\n"
        "  fun m(a: U128, b: String): (U128 | Z)\n"
      : "";
    std::string src =
      "primitive Z\n"
      "interface I\n" + i_sig +
      j_decl +
      "trait T\n"
      "  fun \\noalloc\\ m(a: U128, b: String): (U128 | Z)\n"
      "trait U\n"
      "  fun \\noalloc\\ m(a: U128, b: (String | Z)): (U128 | Z)\n"
      "class D is U\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: (U128 | Z), b: (String | Z)): (U128 | Z) =>\n"
      "    Z\n"
      "class E is U\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: (U128 | Z), b: (String | Z)): (U128 | Z) =>\n"
      "    Z\n"
      "primitive P\n"
      "  fun \\noalloc\\ g[X: (T | U)](x: X): (U128 | Z) =>\n"
      "    x.m(1, \"hi\")\n"
      "  fun \\noalloc\\ f(x: " + recv + "): (U128 | Z) =>\n"
      "    g[" + recv + "](x)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(D)\n"
      "    P.f(E)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("D$box_m_Qoo");
    ASSERT_NE(fn, nullptr);
    EXPECT_TRUE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("non-bare addressof this-> on ((T ref & I ref) | U val)");
    const char* src =
      "use @ext[None](fn:\n"
      "  @{(((T ref & I ref) | U val), U128, U32, Holder box): (U128 | Z)})\n"
      "primitive Z\n"
      "class Holder\n"
      "  new ref create() => None\n"
      "interface I\n"
      "  fun box m(a: U128, b: (U32 | Z), h: Holder box): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(a: U128, b: U32, h: this->Holder ref):\n"
      "    (U128 | Z)\n"
      "trait U\n"
      "  fun \\noalloc\\ box m(a: U128, b: U32, h: Holder box):\n"
      "    (U128 | Z)\n"
      "class C is T\n"
      "  new ref create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | Z), b: (U32 | Z), h: Holder box):\n"
      "    (U128 | Z)\n"
      "  =>\n"
      "    a\n"
      "class D is U\n"
      "  new val create() => None\n"
      "  fun \\noalloc\\ box m(a: U128, b: (U32 | Z), h: Holder box):\n"
      "    (U128 | Z)\n"
      "  =>\n"
      "    Z\n"
      "primitive P\n"
      "  fun f(x: ((T ref & I ref) | U val)) =>\n"
      "    @ext(addressof x.m)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let r1: ((T ref & I ref) | U val) = C\n"
      "    let r2: ((T ref & I ref) | U val) = D\n"
      "    P.f(r1)\n"
      "    P.f(r2)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$box_m_QIoo");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE(
      "non-bare addressof positive this-> on ((T ref & I ref) | U val)");
    const char* src =
      "use @ext[None](fn:\n"
      "  @{(((T ref & I ref) | U val), U128, U32, Holder box): U32})\n"
      "primitive Z\n"
      "class Holder\n"
      "  new ref create() => None\n"
      "interface I\n"
      "  fun box m(k: U128, a: (U32 | Z), h: Holder box): U32\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(k: U128, a: U32, h: this->Holder box): U32\n"
      "trait U\n"
      "  fun \\noalloc\\ box m(k: U128, a: U32, h: Holder box): U32\n"
      "class C is T\n"
      "  new ref create() => None\n"
      "  fun \\noalloc\\ box m(k: (U128 | Z), a: (U32 | Z),\n"
      "    h: Holder box): U32\n"
      "  =>\n"
      "    1\n"
      "class D is U\n"
      "  new val create() => None\n"
      "  fun \\noalloc\\ box m(k: U128, a: (U32 | Z), h: Holder box): U32 =>\n"
      "    2\n"
      "primitive P\n"
      "  fun f(x: ((T ref & I ref) | U val)) =>\n"
      "    @ext(addressof x.m)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let r1: ((T ref & I ref) | U val) = C\n"
      "    let r2: ((T ref & I ref) | U val) = D\n"
      "    P.f(r1)\n"
      "    P.f(r2)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn_fp = mod->getFunction("C$box_m_QIoI");
    ASSERT_NE(fn_fp, nullptr);
    EXPECT_EQ(fn_fp->hasFnAttribute(PONY_ATTR_NOALLOC),
      !target_is_ilp32(opt.triple));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("uncallable fun val on (I box & T box)");
    const char* src =
      "primitive Z\n"
      "class Mut\n"
      "  var n: U32 = 0\n"
      "  new ref create() => None\n"
      "interface I\n"
      "  fun box m(a: U128, b: (U32 | Z)): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ val m(a: U128, b: (U32 | Z)): (U128 | Z)\n"
      "class C is T\n"
      "  let _mut: Mut ref\n"
      "  new ref create(mut': Mut ref) => _mut = mut'\n"
      "  fun \\noalloc\\ box m(a: (U128 | Z), b: (U32 | Z)): (U128 | Z) =>\n"
      "    a\n"
      "primitive P\n"
      "  fun f(x: (I box & T box)): (U128 | Z) =>\n"
      "    x.m(1, Z)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C(Mut))";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$val_m_Qoo");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* cap : {"trn", "iso"})
  {
    SCOPED_TRACE(std::string("uncallable fun val on (I ") + cap + " & T " +
      cap + ")");
    std::string c(cap);
    std::string src =
      "primitive Z\n"
      "interface I\n"
      "  fun box m(a: U128, b: (U32 | Z)): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ val m(a: U128, b: (U32 | Z)): (U128 | Z)\n"
      "class C is T\n"
      "  new " + c + " create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | Z), b: (U32 | Z)): (U128 | Z) =>\n"
      "    a\n"
      "primitive P\n"
      "  fun f(x: (I " + c + " & T " + c + ")): (U128 | Z) =>\n"
      "    x.m(1, Z)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$val_m_Qoo");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("this-> val entry of fun box on (I box & T box)");
    const char* src =
      "primitive Z\n"
      "class Holder\n"
      "  new ref create() => None\n"
      "interface I\n"
      "  fun box m(a: U128, h: Holder ref): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(a: U128, h: this->Holder ref): (U128 | Z)\n"
      "class C is T\n"
      "  new ref create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | Z), h: Holder box): (U128 | Z) =>\n"
      "    Z\n"
      "primitive P\n"
      "  fun f(x: (I box & T box), h: Holder ref): (U128 | Z) =>\n"
      "    x.m(1, h)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C, Holder)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn_box = mod->getFunction("C$box_m_Qoo");
    auto fn_ref = mod->getFunction("C$ref_m_Qoo");
    auto fn_val = mod->getFunction("C$val_m_Qoo");
    ASSERT_NE(fn_box, nullptr);
    ASSERT_NE(fn_ref, nullptr);
    ASSERT_NE(fn_val, nullptr);
    EXPECT_TRUE(fn_box->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_TRUE(fn_ref->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(fn_val->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(int mode = 0; mode < 4; mode++)
  {
    std::string recv_cap = (mode == 2) ? "trn" : "iso";
    std::string m_cap = ((mode == 1) || (mode == 2)) ? "ref" : "box";
    std::string left =
      (mode == 3) ? ("I " + recv_cap) : ("TagOnly " + recv_cap);
    SCOPED_TRACE(std::string("positive iso/trn union-of-isect mode=") +
      std::to_string(mode));
    std::string src =
      "interface TagOnly\n"
      "interface I\n"
      "  fun box m(a: U128): U32\n"
      "trait T\n"
      "  fun \\noalloc\\ " + m_cap + " m(a: U128): U32\n"
      "trait U\n"
      "  fun \\noalloc\\ " + m_cap + " m(a: U128): U32\n"
      "class C is T\n"
      "  new " + recv_cap + " create() => None\n"
      "  fun \\noalloc\\ " + m_cap + " m(a: (U128 | None)): U32 => 1\n"
      "class D is U\n"
      "  new " + recv_cap + " create() => None\n"
      "  fun \\noalloc\\ " + m_cap + " m(a: U128): U32 => 2\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: ((" + left + " & T " + recv_cap + ") | U " +
        recv_cap + ")): U32 =>\n"
      "    x.m(1)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(bool is_iso : {true, false})
  {
    std::string recv_cap = is_iso ? "iso" : "trn";
    std::string i_cap = is_iso ? "tag" : "box";
    SCOPED_TRACE(std::string("uncallable fun ") + recv_cap +
      " bypassed by I fun " + i_cap);
    std::string src =
      "primitive Z\n"
      "interface I\n"
      "  fun " + i_cap + " m(a: U128): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ " + recv_cap + " m(a: U128): (U128 | Z)\n"
      "class C is T\n"
      "  new " + recv_cap + " create() => None\n"
      "  fun \\noalloc\\ " + i_cap + " m(a: (U128 | Z)): (U128 | Z) => a\n"
      "primitive P\n"
      "  fun f(x: (I " + recv_cap + " & T " + recv_cap + ")): (U128 | Z) =>\n"
      "    x.m(1)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction(is_iso ? "C$tag_m_Qo" : "C$box_m_Qo");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("partial noalloc member bypassed by non-partial I");
    const char* src =
      "primitive Z\n"
      "interface I\n"
      "  fun box m(a: U128): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(a: U128): (U128 | Z) ?\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | Z)): (U128 | Z) => a\n"
      "primitive P\n"
      "  fun f(x: (I & T)): (U128 | Z) =>\n"
      "    x.m(1)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$box_m_Qo");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("positive partial noalloc intersection (I & T)");
    const char* src =
      "interface I\n"
      "  fun box m(a: U128): U32 ?\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(a: U128): U32 ?\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | None)): U32 => 1\n"
      "class D is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | None)): U32 => 2\n"
      "primitive P\n"
      "  fun f(x: (I & T)): U32 =>\n"
      "    try x.m(1)? else 0 end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$box_m_QI_p");
    ASSERT_NE(fn, nullptr);
    EXPECT_TRUE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(int mode = 0; mode < 3; mode++)
  {
    std::string recv_cap = (mode == 2) ? "trn" : "iso";
    std::string m_cap = (mode == 0) ? "box" : "ref";
    SCOPED_TRACE(std::string("auto-recover non-sendable result mode=") +
      std::to_string(mode));
    std::string src =
      "primitive Z\n"
      "class Holder\n"
      "  new ref create() => None\n"
      "interface I\n"
      "  fun " + m_cap + " m(a: U128): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ " + m_cap + " m(a: U128): (U128 | Z | Holder ref)\n"
      "class C is T\n"
      "  new " + recv_cap + " create() => None\n"
      "  fun \\noalloc\\ " + m_cap + " m(a: (U128 | Z)): (U128 | Z) => a\n"
      "primitive P\n"
      "  fun f(x: (I " + recv_cap + " & T " + recv_cap + ")): (U128 | Z) =>\n"
      "    x.m(1)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction(
      (mode == 0) ? "C$box_m_Qo" : "C$ref_m_Qo");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("nested aliased intersection (AliasI & AliasT)");
    const char* src =
      "primitive Z\n"
      "interface TagOnly\n"
      "interface I\n"
      "  fun box m(a: U128): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ val m(a: U128): (U128 | Z)\n"
      "type AliasI is I iso\n"
      "type AliasT is (TagOnly iso & T iso)\n"
      "class C is T\n"
      "  new iso create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | Z)): (U128 | Z) => a\n"
      "primitive P\n"
      "  fun f(x: (AliasI & AliasT)): (U128 | Z) =>\n"
      "    x.m(1)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn_box = mod->getFunction("C$box_m_Qo");
    auto fn_val = mod->getFunction("C$val_m_Qo");
    ASSERT_NE(fn_box, nullptr);
    ASSERT_NE(fn_val, nullptr);
    EXPECT_FALSE(fn_box->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(fn_val->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(bool zero_param : {false, true})
  {
    SCOPED_TRACE(std::string("this-> iftype guard on fun box zero_param=") +
      (zero_param ? "true" : "false"));
    std::string sig_i = zero_param
      ? "fun box m(): (U128 | Z)"
      : "fun box m(a: U128): (U128 | Z)";
    std::string sig_t_spec = zero_param
      ? "fun \\noalloc\\ box m(): (U128 | Z)\n"
        "    iftype A <: Cell[this->Foo ref] box"
      : "fun \\noalloc\\ box m(a: U128): (U128 | Z)\n"
        "    iftype A <: Cell[this->Foo ref] box";
    std::string sig_c_spec = zero_param
      ? "fun \\noalloc\\ box m(): U128\n"
        "    iftype A <: Cell[this->Foo ref] box\n"
        "  =>\n"
        "    1"
      : "fun \\noalloc\\ box m(a: (U128 | Z)): (U128 | Z)\n"
        "    iftype A <: Cell[this->Foo ref] box\n"
        "  =>\n"
        "    a";
    std::string sig_c_def = zero_param
      ? "fun box m(): U128 => 1"
      : "fun box m(a: (U128 | Z)): (U128 | Z) => a";
    std::string call_expr = zero_param ? "x.m()" : "x.m(1)";
    std::string src =
      "primitive Z\n"
      "class Foo\n"
      "  new ref create() => None\n"
      "interface Cell[X: Foo #any]\n"
      "  fun box get(): X\n"
      "interface I\n"
      "  " + sig_i + "\n"
      "trait T[A: Any #any]\n"
      "  " + sig_t_spec + "\n"
      "  " + sig_i + "\n"
      "class C[A: Any #any] is T[A]\n"
      "  new ref create() => None\n"
      "  " + sig_c_spec + "\n"
      "  " + sig_c_def + "\n"
      "primitive P\n"
      "  fun f(x: (I ref & T[Cell[Foo box] box] ref)): (U128 | Z) =>\n"
      "    " + call_expr + "\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C[Cell[Foo box] box])";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction(
      zero_param ? "C_Cell_Foo_box_box$box_m_o"
        : "C_Cell_Foo_box_box$box_m_Qo");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(int mode = 0; mode < 2; mode++)
  {
    SCOPED_TRACE(std::string("positive ref union this-> mode=") +
      std::to_string(mode));
    std::string iu_sig = (mode == 0)
      ? "fun box m(a: U128, h: this->Holder ref): U32"
      : "fun ref m(a: U128, h: Holder ref): U32";
    std::string u_sig = (mode == 0)
      ? "fun \\noalloc\\ box m(a: U128, h: this->Holder ref): U32"
      : "fun \\noalloc\\ ref m(a: U128, h: Holder ref): U32";
    std::string t_sig = (mode == 0)
      ? "fun \\noalloc\\ ref m(a: U128, h: Holder ref): U32"
      : "fun \\noalloc\\ box m(a: U128, h: this->Holder ref): U32";
    std::string src =
      "class Holder\n"
      "  new ref create() => None\n"
      "interface I\n"
      "  " + iu_sig + "\n"
      "trait T\n"
      "  " + t_sig + "\n"
      "trait U\n"
      "  " + u_sig + "\n"
      "class C is T\n"
      "  new ref create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | None), h: Holder box): U32 => 1\n"
      "class D is U\n"
      "  new ref create() => None\n"
      "  fun \\noalloc\\ box m(a: U128, h: Holder box): U32 => 2\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: ((I ref & T ref) | U ref),\n"
      "    h: Holder ref): U32\n"
      "  =>\n"
      "    x.m(1, h)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C, Holder)\n"
      "    P.f(D, Holder)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(bool three_member : {false, true})
  {
    SCOPED_TRACE(std::string("iso arity-mismatched sibling three_member=") +
      (three_member ? "true" : "false"));
    std::string recv = three_member
      ? "((I iso & J iso & T iso) | U iso)"
      : "((I iso & T iso) | U iso)";
    std::string src =
      "interface I\n"
      "  fun tag m(): U32\n"
      "interface J\n"
      "  fun ref m(a: U128): U32\n"
      "trait T\n"
      "  fun \\noalloc\\ ref m(a: U128): U32\n"
      "trait U\n"
      "  fun \\noalloc\\ ref m(a: U128): U32\n"
      "class D is U\n"
      "  new iso create() => None\n"
      "  fun \\noalloc\\ ref m(a: (U128 | None)): U32 => 1\n"
      "class E is U\n"
      "  new iso create() => None\n"
      "  fun \\noalloc\\ ref m(a: (U128 | None)): U32 => 2\n"
      "primitive P\n"
      "  fun \\noalloc\\ g[X: (T iso | U iso)](x: X): U32 =>\n"
      "    x.m(1)\n"
      "  fun \\noalloc\\ f(x: " + recv + "): U32 =>\n"
      "    g[" + recv + "](consume x)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(D)\n"
      "    P.f(E)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE(
      "fun box this-> result auto-recover bypass on (I iso & T iso)");
    const char* src =
      "primitive Z\n"
      "class Holder\n"
      "  new ref create() => None\n"
      "interface I\n"
      "  fun box m(a: U128): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(a: U128): (U128 | Z | this->Holder ref)\n"
      "class C is T\n"
      "  new iso create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | Z)): (U128 | Z) => a\n"
      "primitive P\n"
      "  fun f(x: (I iso & T iso)): (U128 | Z) =>\n"
      "    x.m(1)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn_box = mod->getFunction("C$box_m_Qo");
    auto fn_ref = mod->getFunction("C$ref_m_Qo");
    auto fn_val = mod->getFunction("C$val_m_Qo");
    ASSERT_NE(fn_box, nullptr);
    ASSERT_NE(fn_ref, nullptr);
    ASSERT_NE(fn_val, nullptr);
    EXPECT_FALSE(fn_box->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(fn_ref->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(fn_val->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("iso union both members non-sendable result ((T & T2) | U)");
    const char* src =
      "class Box\n"
      "  new ref create() => None\n"
      "trait T\n"
      "  fun \\noalloc\\ ref m(a: U128): Box ref\n"
      "trait T2\n"
      "  fun \\noalloc\\ ref m(a: U128): Box ref\n"
      "trait U\n"
      "  fun \\noalloc\\ ref m(a: U128): Box ref\n"
      "class C is (T & T2)\n"
      "  let _b: Box = Box\n"
      "  new iso create() => None\n"
      "  fun \\noalloc\\ ref m(a: (U128 | None)): Box ref => _b\n"
      "class D is U\n"
      "  let _b: Box = Box\n"
      "  new iso create() => None\n"
      "  fun \\noalloc\\ ref m(a: (U128 | None)): Box ref => _b\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: ((T iso & T2 iso) | U iso)): Box ref =>\n"
      "    (consume x).m(1)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("positive direct call on ((I iso & T iso) | U iso) WRITE");
    const char* src =
      "class Holder\n"
      "  new val create() => None\n"
      "interface I\n"
      "  fun box m(a: U128, h: Holder val): U32\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(a: U128, h: (Holder val | Holder ref)): U32\n"
      "trait U\n"
      "  fun \\noalloc\\ box m(a: U128, h: Holder val): U32\n"
      "class C is T\n"
      "  new iso create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | None),\n"
      "    h: (Holder val | Holder ref)): U32\n"
      "  =>\n"
      "    1\n"
      "class D is U\n"
      "  new iso create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | None), h: Holder val): U32 => 2\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: ((I iso & T iso) | U iso),\n"
      "    h: Holder val): U32\n"
      "  =>\n"
      "    x.m(1, h)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C, Holder)\n"
      "    P.f(D, Holder)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("forwarding addressof WRITE auto-recover bypass on iso");
    const char* src =
      "use @ext[None](\n"
      "  fn: @{(((I iso & J iso & T iso) | (U iso & K iso)),\n"
      "  U128, U32): (U128 | Z)})\n"
      "primitive Z\n"
      "class Holder\n"
      "  new ref create() => None\n"
      "interface I\n"
      "  fun box m(a: U128, b: U32): (U128 | Z)\n"
      "interface J\n"
      "  fun box m(a: (U128 | Z), b: Holder ref): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(a: U128,\n"
      "    b: (U32 | Holder ref)): (U128 | Z | String)\n"
      "trait U\n"
      "  fun \\noalloc\\ box m(a: U128, b: U32): (U128 | Z)\n"
      "interface K\n"
      "  fun val m(a: U128, b: (U32 | Holder ref)): (U128 | Z)\n"
      "class C is T\n"
      "  new iso create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | Z),\n"
      "    b: (U32 | Holder ref)): (U128 | Z)\n"
      "  =>\n"
      "    a\n"
      "primitive P\n"
      "  fun f(x: ((I iso & J iso & T iso) | (U iso & K iso))) =>\n"
      "    @ext(addressof x.m)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn_fp = mod->getFunction("C$ref_m_QIo");
    ASSERT_NE(fn_fp, nullptr);
    EXPECT_FALSE(fn_fp->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE(
      "forwarding addressof WRITE bypass with same-conversion tuple param");
    const char* src =
      "use @ext[None](\n"
      "  fn: @{(((T iso & I iso) | (K iso & U iso)),\n"
      "  U128, (SubBoxed val, U32)): (U128 | Z)})\n"
      "primitive Z\n"
      "interface Boxed\n"
      "  fun box id(): U32\n"
      "class SubBoxed\n"
      "  new val create() => None\n"
      "  fun box id(): U32 => 1\n"
      "interface I\n"
      "  fun box m(a: U128, b: (SubBoxed val, U32)): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(a: U128,\n"
      "    b: (Boxed box, U32)): (U128 | Z | String)\n"
      "trait U\n"
      "  fun \\noalloc\\ box m(a: U128, b: (SubBoxed val, U32)): (U128 | Z)\n"
      "interface K\n"
      "  fun val m(a: U128, b: (Boxed box, U32)): (U128 | Z | String)\n"
      "class C is T\n"
      "  new iso create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | Z),\n"
      "    b: (Boxed box, U32)): (U128 | Z)\n"
      "  =>\n"
      "    Z\n"
      "primitive P\n"
      "  fun f(x: ((T iso & I iso) | (K iso & U iso))) =>\n"
      "    @ext(addressof x.m)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn_m =
      mod->getFunction("C$ref_m_Q2ToIo.t2_Boxed_box_U32_val.");
    auto fn_fp =
      mod->getFunction("C$ref_m_Q2ToIo.t2_SubBoxed_val_U32_val.");
    ASSERT_NE(fn_m, nullptr);
    ASSERT_NE(fn_fp, nullptr);
    EXPECT_FALSE(fn_fp->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  if(!target_is_ilp32(opt.triple))
  {
    SCOPED_TRACE(
      "forwarding addressof WRITE bypass with same-conversion U32 param");
    const char* src =
      "use @ext[None](\n"
      "  fn: @{(((T iso & I iso) | (K iso & U iso)),\n"
      "  U128, U32): (U128 | Z)})\n"
      "primitive Z\n"
      "class Holder\n"
      "  new ref create() => None\n"
      "interface I\n"
      "  fun box m(a: U128, b: U32): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(a: U128,\n"
      "    b: (U32 | Holder ref)): (U128 | Z | String)\n"
      "trait U\n"
      "  fun \\noalloc\\ box m(a: U128, b: U32): (U128 | Z)\n"
      "interface K\n"
      "  fun val m(a: U128, b: (U32 | Holder ref)): (U128 | Z | String)\n"
      "class C is T\n"
      "  new iso create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | Z),\n"
      "    b: (U32 | Holder ref)): (U128 | Z)\n"
      "  =>\n"
      "    Z\n"
      "primitive P\n"
      "  fun f(x: ((T iso & I iso) | (K iso & U iso))) =>\n"
      "    @ext(addressof x.m)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn_m = mod->getFunction("C$ref_m_Qoo");
    auto fn_fp = mod->getFunction("C$ref_m_QIo");
    ASSERT_NE(fn_m, nullptr);
    ASSERT_NE(fn_fp, nullptr);
    EXPECT_FALSE(fn_fp->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE(
      "auto-recover bypass on mixed-cap union ((I trn & T trn) | U iso)");
    const char* src =
      "primitive Z\n"
      "class Holder\n"
      "  new val create() => None\n"
      "interface I\n"
      "  fun ref m(a: U128): (Holder tag | U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ ref m(a: U128): (Holder box | U128 | Z)\n"
      "trait U\n"
      "  fun \\noalloc\\ ref m(a: U128): (Holder tag | U128 | Z)\n"
      "class C is T\n"
      "  new iso create() => None\n"
      "  fun \\noalloc\\ ref m(a: (U128 | Z)): (Holder val | U128 | Z) => a\n"
      "primitive P\n"
      "  fun f(x: ((I trn & T trn) | U iso)): (Holder tag | U128 | Z) =>\n"
      "    x.m(1)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$ref_m_Qo");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE(
      "positive consume on ((I trn & T trn) | U iso) both box result");
    const char* src =
      "class Holder\n"
      "  new val create() => None\n"
      "interface I\n"
      "  fun ref m(a: U128): Holder box\n"
      "trait T\n"
      "  fun \\noalloc\\ ref m(a: U128): Holder box\n"
      "trait U\n"
      "  fun \\noalloc\\ ref m(a: U128): Holder box\n"
      "class C is T\n"
      "  let _h: Holder val = Holder\n"
      "  new iso create() => None\n"
      "  fun \\noalloc\\ ref m(a: (U128 | None)): Holder box => _h\n"
      "class D is U\n"
      "  let _h: Holder val = Holder\n"
      "  new iso create() => None\n"
      "  fun \\noalloc\\ ref m(a: (U128 | None)): Holder box => _h\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: ((I trn & T trn) | U iso)): Holder box =>\n"
      "    (consume x).m(1)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE(
      "positive non-recoverable fun iso sibling in ((I iso & T iso) | U iso)");
    const char* src =
      "primitive Z\n"
      "class Holder\n"
      "  new ref create() => None\n"
      "interface I\n"
      "  fun iso m(a: U128): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ ref m(a: U128): (Holder ref | U128 | Z)\n"
      "trait U\n"
      "  fun \\noalloc\\ ref m(a: U128): (Holder ref | U128 | Z)\n"
      "class C is T\n"
      "  new iso create() => None\n"
      "  fun \\noalloc\\ tag m(a: (U128 | Z)): (U128 | Z) => Z\n"
      "class D is U\n"
      "  new iso create() => None\n"
      "  fun \\noalloc\\ ref m(a: (U128 | Z)): (Holder ref | U128 | Z) => Z\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: ((I iso & T iso) | U iso)):\n"
      "    (Holder ref | U128 | Z)\n"
      "  =>\n"
      "    (consume x).m(1)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("fun box sibling leaf-cap iftype auto-recover bypass on iso");
    const char* src =
      "primitive Z\n"
      "class Foo\n"
      "  new ref create() => None\n"
      "class Holder\n"
      "  new ref create() => None\n"
      "interface Cell[X: Foo #any]\n"
      "  fun box get(): X\n"
      "interface I[A: Any #any]\n"
      "  fun box m(a: U128): (U128 | Z)\n"
      "    iftype A <: Cell[this->Foo ref] box\n"
      "  fun box m(a: U128): (Holder ref | U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(a: U128): (Holder ref | U128 | Z)\n"
      "class C is T\n"
      "  new iso create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | Z)): (U128 | Z) => a\n"
      "primitive P\n"
      "  fun f(x: (I[Cell[Foo ref] box] iso & T iso)):\n"
      "    (Holder ref | U128 | Z)\n"
      "  =>\n"
      "    (consume x).m(1)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn_box = mod->getFunction("C$box_m_Qo");
    auto fn_ref = mod->getFunction("C$ref_m_Qo");
    auto fn_val = mod->getFunction("C$val_m_Qo");
    ASSERT_NE(fn_box, nullptr);
    ASSERT_NE(fn_ref, nullptr);
    ASSERT_NE(fn_val, nullptr);
    EXPECT_FALSE(fn_box->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(fn_ref->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(fn_val->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE(
      "fun box leaf-cap typearg constraint on ((I ref & T ref) | U val)");
    const char* src =
      "primitive Z\n"
      "class Holder\n"
      "  new ref create() => None\n"
      "interface Cell[X: Holder #any]\n"
      "  fun box get(): X\n"
      "interface I\n"
      "  fun box m[A: Cell[this->Holder ref] box](a: U128,\n"
      "    b: (String | Z)): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ box m[A: Any #any](a: U128, b: String): (U128 | Z)\n"
      "trait U\n"
      "  fun \\noalloc\\ box m[A: Any #any](a: U128,\n"
      "    b: (String | Z)): (U128 | Z)\n"
      "class C is T\n"
      "  new ref create() => None\n"
      "  fun \\noalloc\\ box m[A: Any #any](a: (U128 | Z),\n"
      "    b: (String | Z)): (U128 | Z)\n"
      "  =>\n"
      "    match b\n"
      "    | let _: String => Z\n"
      "    | Z => a\n"
      "    end\n"
      "class D is U\n"
      "  new val create() => None\n"
      "  fun \\noalloc\\ box m[A: Any #any](a: U128,\n"
      "    b: (String | Z)): (U128 | Z)\n"
      "  =>\n"
      "    Z\n"
      "primitive P\n"
      "  fun f(x: ((I ref & T ref) | U val)): (U128 | Z) =>\n"
      "    x.m[Cell[Holder ref] box](1, Z)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let r1: ((I ref & T ref) | U val) = C\n"
      "    let r2: ((I ref & T ref) | U val) = D\n"
      "    P.f(r1)\n"
      "    P.f(r2)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(bool bare : {false, true})
  {
    SCOPED_TRACE(std::string("constructable typeparam bypass ") +
      (bare ? "bare" : "non-bare"));
    std::string at = bare ? "@" : "box ";
    std::string src =
      "interface Mk\n"
      "  new create()\n"
      "primitive Z\n"
      "interface I\n"
      "  fun " + at + "m[A: (Mk | Mk)](a: U128): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ " + at + "m[A: Mk](a: U128): (U128 | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ " + at +
        "m[A: (Mk | Mk)](a: (U128 | Z)): (U128 | Z) => a\n"
      "primitive P\n"
      "  fun f(x: (I & T)): (U128 | Z) =>\n"
      "    x.m[Mk](1)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction(
      bare ? "C$m__Mk_ref_Qo_v" : "C$box_m__Mk_ref_Qo");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("positive constructable concrete typearg on (I & T)");
    const char* src =
      "interface Mk\n"
      "  new create()\n"
      "class Impl\n"
      "  new create() => None\n"
      "interface I\n"
      "  fun box m[A: (Mk | Mk)](a: U128): U32\n"
      "trait T\n"
      "  fun \\noalloc\\ box m[A: Mk](a: U128): U32\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box m[A: (Mk | Mk)](a: (U128 | None)): U32 => 1\n"
      "class D is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box m[A: (Mk | Mk)](a: (U128 | None)): U32 => 2\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: (I & T)): U32 =>\n"
      "    x.m[Impl](1)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocIntersectionRecoveryAndEphemerality)
{
  {
    SCOPED_TRACE("pure union interface subtype");
    const char* src =
      "interface I1\n"
      "  fun a1(): U32\n"
      "interface I2\n"
      "  fun a2(): U32\n"
      "class Arg\n"
      "  new create() => None\n"
      "  fun a1(): U32 => 1\n"
      "  fun a2(): U32 => 2\n"
      "trait T1\n"
      "  fun \\noalloc\\ m(a: U128, b: I1): U32\n"
      "trait T2\n"
      "  fun \\noalloc\\ m(a: U128, b: (I1 & I2)): U32\n"
      "class C1 is T1\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: (U128 | None), b: I1): U32 => 1\n"
      "class C2 is T2\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: U128, b: (I1 & I2)): U32 => 2\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: (T1 | T2), b: Arg): U32 =>\n"
      "    x.m(1, b)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C1, Arg)\n"
      "    P.f(C2, Arg)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("pure union parameterized with iso typearg");
    const char* src =
      "class Holder\n"
      "  new iso create() => None\n"
      "trait T1[A: Any #any]\n"
      "  fun \\noalloc\\ m(a: U128, h: A!): U32\n"
      "trait T2[A: Any #any]\n"
      "  fun \\noalloc\\ m(a: U128, h: A!): U32\n"
      "class C1 is T1[Holder iso]\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: (U128 | None), h: Holder tag): U32 => 1\n"
      "class C2 is T2[Holder iso]\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: U128, h: Holder tag): U32 => 2\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: (T1[Holder iso] | T2[Holder iso]),\n"
      "    h: Holder tag): U32\n"
      "  =>\n"
      "    x.m(1, h)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let h: Holder iso = Holder\n"
      "    let t: Holder tag = h\n"
      "    P.f(C1, t)\n"
      "    P.f(C2, t)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("pure bare union");
    const char* src =
      "trait T1\n"
      "  fun \\noalloc\\ @m(a: U128, b: U32): U32\n"
      "trait T2\n"
      "  fun \\noalloc\\ @m(a: U128, b: U32): U32\n"
      "class C1 is T1\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | None), b: U32): U32 => 1\n"
      "class C2 is T2\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: U128, b: U32): U32 => 2\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: (T1 | T2)): U32 =>\n"
      "    x.m(1, 2)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C1)\n"
      "    P.f(C2)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("addressof iso parameter fits val trait parameter");
    const char* src =
      "use @ext[None](fn: @{(U128, Holder iso): U32})\n"
      "class Holder\n"
      "  new iso create() => None\n"
      "interface I\n"
      "  fun @m(a: U128, h: Holder iso): U32\n"
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128, h: Holder val): (U32 | None)\n"
      "trait U\n"
      "  fun \\noalloc\\ @m(a: U128, h: Holder iso): U32\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | None), h: Holder box): U32 => 1\n"
      "primitive P\n"
      "  fun f(x: ((I & T) | U)) =>\n"
      "    @ext(addressof x.m)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src);
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$m_QoI_v");
    ASSERT_NE(fn, nullptr);
    EXPECT_TRUE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(const char* type : {"(I & T)", "(T & I)"})
  {
    for(const char* elem : {"U8", "None"})
    {
      SCOPED_TRACE(std::string("recovered Pointer ") + type + " " + elem);
      std::string src =
        "interface I\n"
        "  fun @m(a: U128, p: Pointer[" + std::string(elem) + "] box): U32\n"
        "trait T\n"
        "  fun \\noalloc\\ @m(a: U128, p: Pointer[" + std::string(elem) +
          "] val): U32\n"
        "class C is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None), p: Pointer[" +
          std::string(elem) + "] box): U32 => 1\n"
        "class D is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None), p: Pointer[" +
          std::string(elem) + "] box): U32 => 2\n"
        "primitive P\n"
        "  fun \\noalloc\\ f(x: " + std::string(type) + "): U32 =>\n"
        "    x.m(1, Pointer[U8])\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.f(C)\n"
        "    P.f(D)";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }

    for(bool to_none : {false, true})
    {
      std::string recv = to_none ? std::string(type)
        : (std::string(type) == "(I & T)" ? "(I[A] & T[A])" : "(T[A] & I[A])");
      std::string targ = to_none ? "" : "[A: Any val]";
      std::string p_elem = to_none ? "None" : "A";
      std::string c_trait = to_none ? "T" : "T[U8]";
      std::string c_elem = to_none ? "None" : "U8";
      SCOPED_TRACE(std::string("generic recovered Pointer ") + recv +
        (to_none ? " None" : " A"));
      std::string src =
        "interface I" + targ + "\n"
        "  fun @m(a: U128, p: Pointer[" + p_elem + "] box): U32\n"
        "trait T" + targ + "\n"
        "  fun \\noalloc\\ @m(a: U128, p: Pointer[" + p_elem + "] val): U32\n"
        "class C is " + c_trait + "\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None), p: Pointer[" + c_elem +
          "] box): U32 => 1\n"
        "class D is " + c_trait + "\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None), p: Pointer[" + c_elem +
          "] box): U32 => 2\n"
        "primitive P\n"
        "  fun \\noalloc\\ f[A: Any val](x: " + recv + "): U32 =>\n"
        "    x.m(1, Pointer[A])\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.f[U8](C)\n"
        "    P.f[U8](D)";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }

    {
      SCOPED_TRACE(std::string("bare Pointer[U8] val arg to Pointer[None] ") +
        type);
      std::string src =
        "interface I\n"
        "  fun @m(a: U128, p: Pointer[None] box): U32\n"
        "trait T\n"
        "  fun \\noalloc\\ @m(a: U128, p: Pointer[None] val): U32\n"
        "class C is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None), p: Pointer[None] box): U32 =>\n"
        "    1\n"
        "class D is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None), p: Pointer[None] box): U32 =>\n"
        "    2\n"
        "primitive P\n"
        "  fun \\noalloc\\ f(x: " + std::string(type) +
          ", p: Pointer[U8] val): U32 =>\n"
        "    x.m(1, p)\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    let p: Pointer[U8] val = Pointer[U8]\n"
        "    P.f(C, p)\n"
        "    P.f(D, p)";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }

    {
      SCOPED_TRACE(std::string("recovered Holder ") + type);
      std::string src =
        "class Holder\n"
        "  let n: U32\n"
        "  new ref create() => n = 0\n"
        "interface I\n"
        "  fun @m(a: U128, h: Holder box): U32\n"
        "trait T\n"
        "  fun \\noalloc\\ @m(a: U128, h: Holder val): U32\n"
        "class C is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None), h: Holder box): U32 => 1\n"
        "class D is T\n"
        "  new create() => None\n"
        "  fun \\noalloc\\ @m(a: (U128 | None), h: Holder box): U32 => 2\n"
        "primitive P\n"
        "  fun f(x: " + std::string(type) + "): U32 =>\n"
        "    x.m(1, Holder)\n"
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.f(C)\n"
        "    P.f(D)";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      auto mod = llvm::unwrap(compile->module);
      auto fn = mod->getFunction("C$m_QoI_v");
      ASSERT_NE(fn, nullptr);
      EXPECT_TRUE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
      EXPECT_FALSE(run_noalloc_check()) << errors_text();
    }
  }

  {
    SCOPED_TRACE("non-recovered box variable (I & T)");
    const char* src =
      "primitive Z\n"
      "class Holder\n"
      "  new box create() => None\n"
      "interface I\n"
      "  fun @m(a: U128, h: Holder box): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128, h: Holder val): (U128 | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | Z), h: Holder box): (U128 | Z) =>\n"
      "    a\n"
      "primitive P\n"
      "  fun f(x: (I & T), h: Holder box): (U128 | Z) =>\n"
      "    x.m(1, h)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C, Holder)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  {
    SCOPED_TRACE("non-ephemeral Holder iso rejected against T Holder iso");
    const char* src =
      "primitive Z\n"
      "class Holder\n"
      "  new iso create() => None\n"
      "interface I\n"
      "  fun @m(a: U128, h: Holder tag): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ @m(a: U128, h: Holder iso): (U128 | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | Z), h: Holder tag): (U128 | Z) =>\n"
      "    a\n"
      "primitive P\n"
      "  fun make_iso(): Holder iso => Holder\n"
      "  fun f(x: (I & T)): (U128 | Z) =>\n"
      "    x.m(1, make_iso())\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(bool eph_first : {false, true})
  {
    SCOPED_TRACE(std::string("merged iso/iso^ bare ") +
      (eph_first ? "eph_first" : "noneph_first"));
    std::string calls = eph_first
      ? "    P.f_eph(C2)\n    P.f_noneph(C1)\n"
      : "    P.f_noneph(C1)\n    P.f_eph(C2)\n";
    std::string src =
      "primitive Z\n"
      "class Holder\n"
      "  new iso create() => None\n"
      "  new tag make_tag() => None\n"
      "interface I\n"
      "  fun @m(a: U128, b: Holder tag): (U128 | Z)\n"
      "trait T[A: Any #any]\n"
      "  fun \\noalloc\\ @m(a: U128, b: A!): (U128 | Z)\n"
      "class C1 is T[Holder iso]\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | Z), b: Holder tag): (U128 | Z) =>\n"
      "    a\n"
      "class C2 is T[Holder iso^]\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U128 | Z), b: Holder tag): (U128 | Z) =>\n"
      "    a\n"
      "primitive P\n"
      "  fun f_noneph(x: (I & T[Holder iso])): (U128 | Z) =>\n"
      "    x.m(1, Holder.make_tag())\n"
      "  fun f_eph(x: (I & T[Holder iso^])): (U128 | Z) =>\n"
      "    x.m(1, Holder.make_tag())\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + calls;

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(bool eph_first : {false, true})
  {
    SCOPED_TRACE(std::string("merged iso/iso^ union ") +
      (eph_first ? "eph_first" : "noneph_first"));
    std::string calls = eph_first
      ? "    P.f_eph(C)\n    P.f_eph(D)\n"
        "    P.f_noneph(C)\n    P.f_noneph(D)\n"
      : "    P.f_noneph(C)\n    P.f_noneph(D)\n"
        "    P.f_eph(C)\n    P.f_eph(D)\n";
    std::string src =
      "primitive Z\n"
      "class Holder\n"
      "  new iso create() => None\n"
      "  new tag make_tag() => None\n"
      "interface I[A: Any #any]\n"
      "  fun m(a: U128, b: A!): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ m(a: U128, b: Holder iso): (U128 | Z)\n"
      "trait U\n"
      "  fun \\noalloc\\ m(a: U128, b: Holder tag): (U128 | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: (U128 | Z), b: Holder tag): (U128 | Z) =>\n"
      "    a\n"
      "class D is U\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: U128, b: Holder tag): (U128 | Z) =>\n"
      "    Z\n"
      "primitive P\n"
      "  fun f_eph(x: ((I[Holder iso^] & T) | U)): (U128 | Z) =>\n"
      "    x.m(1, Holder)\n"
      "  fun f_noneph(x: ((I[Holder iso] & T) | U)): (U128 | Z) =>\n"
      "    x.m(1, Holder.make_tag())\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + calls;

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(bool bare : {true, false})
  {
    SCOPED_TRACE(std::string("monomorphic param on (I & T[Holder iso]) ") +
      (bare ? "bare" : "non-bare"));
    std::string at = bare ? "@" : "box ";
    std::string src =
      "class Holder\n"
      "  new iso create() => None\n"
      "interface I\n"
      "  fun box tag_i(): U32\n"
      "  fun " + at + "m(a: U128, b: U32): U32\n"
      "trait T[A: Any #any]\n"
      "  fun \\noalloc\\ " + at + "m(a: U128, b: U32): U32\n"
      "class C is T[Holder iso]\n"
      "  new create() => None\n"
      "  fun box tag_i(): U32 => 1\n"
      "  fun \\noalloc\\ " + at + "m(a: (U128 | None), b: U32): U32 => 1\n"
      "class D is T[Holder iso]\n"
      "  new create() => None\n"
      "  fun box tag_i(): U32 => 2\n"
      "  fun \\noalloc\\ " + at + "m(a: (U128 | None), b: U32): U32 => 2\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: (I & T[Holder iso])): U32 =>\n"
      "    x.m(1, 2)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(int mode = 0; mode < 3; mode++)
  {
    bool bare = (mode < 2);
    std::string recv = (mode == 0) ? "(TagOnly & T[Holder iso])"
      : ((mode == 1) ? "(TagOnly & AliasT)"
        : "((TagOnly & T[Holder iso]) | U)");
    SCOPED_TRACE(std::string("single-declarer T[Holder iso] param A mode=") +
      std::to_string(mode));
    std::string at = bare ? "@" : "box ";
    std::string d_trait = (mode == 2) ? "U" : "T[Holder iso]";
    std::string src =
      "class Holder\n"
      "  new iso create() => None\n"
      "interface TagOnly\n"
      "trait T[A: Any #any]\n"
      "  fun \\noalloc\\ " + at + "m(a: U128, h: A): U32\n"
      "type AliasT is T[Holder iso]\n"
      "trait U\n"
      "  fun \\noalloc\\ " + at + "m(a: U128, h: Holder iso): U32\n"
      "class C is T[Holder iso]\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ " + at +
        "m(a: (U128 | None), h: Holder iso): U32 => 1\n"
      "class D is " + d_trait + "\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ " + at +
        "m(a: (U128 | None), h: Holder iso): U32 => 2\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: " + recv + ", h: Holder iso): U32 =>\n"
      "    x.m(1, consume h)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C, Holder)\n"
      "    P.f(D, Holder)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(bool eph_first : {true, false})
  {
    SCOPED_TRACE(std::string(
      "merged trn/trn^ ephemeral auto-recover result A! eph_first=") +
      (eph_first ? "true" : "false"));
    std::string calls = eph_first
      ? "    P.f_eph(C2)\n    P.f_trn(C)\n"
      : "    P.f_trn(C)\n    P.f_eph(C2)\n";
    std::string src =
      "primitive Z\n"
      "class Holder\n"
      "  new trn create() => None\n"
      "interface I\n"
      "  fun ref m(a: U128): (U128 | Z)\n"
      "trait T[A: Any #any]\n"
      "  fun \\noalloc\\ ref m(a: U128): (U128 | Z | A!)\n"
      "class C is T[Holder trn]\n"
      "  new trn create() => None\n"
      "  fun \\noalloc\\ ref m(a: (U128 | Z)): (U128 | Z) => a\n"
      "class C2 is T[Holder trn^]\n"
      "  new trn create() => None\n"
      "  fun \\noalloc\\ ref m(a: (U128 | Z)): (U128 | Z) => a\n"
      "primitive P\n"
      "  fun f_trn(x: (I trn & T[Holder trn] trn)): (U128 | Z) =>\n"
      "    x.m(1)\n"
      "  fun f_eph(x: (I trn & T[Holder trn^] trn)): (U128 | Z) =>\n"
      "    x.m(1)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + calls;

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$ref_m_Qo");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(bool eph_first : {true, false})
  {
    SCOPED_TRACE(std::string(
      "merged trn/trn^ sibling ephemeral auto-recover result A! eph_first=") +
      (eph_first ? "true" : "false"));
    std::string calls = eph_first
      ? "    P.f_eph(C)\n    P.f_trn(C2)\n"
      : "    P.f_trn(C2)\n    P.f_eph(C)\n";
    std::string src =
      "primitive Z\n"
      "class Holder\n"
      "  new trn create() => None\n"
      "interface I[A: Any #any]\n"
      "  fun ref m(a: U128): (U128 | Z | A!)\n"
      "trait T\n"
      "  fun \\noalloc\\ ref m(a: U128):\n"
      "    (U128 | Z | Holder ref | Holder trn | String)\n"
      "class C is T\n"
      "  new trn create() => None\n"
      "  fun \\noalloc\\ ref m(a: (U128 | Z)): (U128 | Z) => a\n"
      "class C2 is T\n"
      "  new trn create() => None\n"
      "  fun \\noalloc\\ ref m(a: (U128 | Z)): (U128 | Z) => a\n"
      "primitive P\n"
      "  fun f_eph(x: (I[Holder trn^] trn & T trn)):\n"
      "    (U128 | Z | Holder trn)\n"
      "  =>\n"
      "    (consume x).m(1)\n"
      "  fun f_trn(x: (I[Holder trn] trn & T trn)):\n"
      "    (U128 | Z | Holder box)\n"
      "  =>\n"
      "    x.m(1)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + calls;

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C2$ref_m_Qo");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(bool param_first : {true, false})
  {
    SCOPED_TRACE(std::string(
      "sibling ephemeral param before/after unsafe WRITE param on addressof ") +
      (param_first ? "first" : "second"));
    std::string i_params = param_first
      ? "a: A!, b: Holder ref, c: (U128 | Z)"
      : "b: Holder ref, a: A!, c: (U128 | Z)";
    std::string k_params = param_first
      ? "a: Holder box, b: Holder ref, c: (U128 | Z)"
      : "b: Holder ref, a: Holder box, c: (U128 | Z)";
    std::string src =
      "use @ext[None](fn:\n"
      "  @{(((I[Holder trn] trn & T[Holder trn] trn) | (K trn & U trn)),\n"
      "  Holder val, Holder val, U128): (U128 | Holder box | String | Z)})\n"
      "primitive Z\n"
      "class Holder\n"
      "  new val create() => None\n"
      "  new trn make_trn() => None\n"
      "interface I[A: Any #any]\n"
      "  fun ref m(" + i_params + "): (U128 | Holder box | String)\n"
      "trait T[A: Any #any]\n"
      "  fun \\noalloc\\ ref m(a: Holder val, b: Holder val,\n"
      "    c: U128): (U128 | A! | String)\n"
      "trait U\n"
      "  fun \\noalloc\\ ref m(a: Holder val, b: Holder val,\n"
      "    c: U128): (U128 | Holder box | Z)\n"
      "interface K\n"
      "  fun iso m(" + k_params + "): (U128 | Holder box | Z)\n"
      "class C is T[Holder trn]\n"
      "  let _h: Holder val = Holder\n"
      "  new trn create() => None\n"
      "  fun \\noalloc\\ ref m(a: Holder box, b: Holder box,\n"
      "    c: (U128 | Z)): (U128 | Holder box)\n"
      "  =>\n"
      "    _h\n"
      "primitive P\n"
      "  fun f(x: ((I[Holder trn] trn & T[Holder trn] trn) |\n"
      "    (K trn & U trn)))\n"
      "  =>\n"
      "    @ext(addressof x.m)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$ref_m_ooQo");
    ASSERT_NE(fn, nullptr);
    EXPECT_TRUE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(bool eph_first : {true, false})
  {
    SCOPED_TRACE(std::string(
      "merged trn/trn^ sibling ephemeral WRITE param A! on addressof ") +
      (eph_first ? "eph_first=true" : "eph_first=false"));
    std::string calls = eph_first
      ? "    P.f_eph(C2)\n    P.f_noneph(C, Holder)\n"
      : "    P.f_noneph(C, Holder)\n    P.f_eph(C2)\n";
    std::string src =
      "use @ext[None](fn:\n"
      "  @{(((I[Holder trn^] trn & J trn & T trn) | U trn),\n"
      "  Holder trn, U128): (U128 | Z)})\n"
      "primitive Z\n"
      "class Holder\n"
      "  new val create() => None\n"
      "interface I[A: Any #any]\n"
      "  fun ref m(a: A!, b: U128): (U128 | Z)\n"
      "interface J\n"
      "  fun ref m(a: Holder box, b: (U128 | Z)): (U128 | Z | Holder ref)\n"
      "trait T\n"
      "  fun \\noalloc\\ ref m(a: Holder box, b: U128):\n"
      "    (U128 | Z | Holder ref)\n"
      "trait U\n"
      "  fun \\noalloc\\ ref m(a: Holder trn, b: U128): (U128 | Z)\n"
      "class C is T\n"
      "  new trn create() => None\n"
      "  fun \\noalloc\\ ref m(a: Holder box, b: (U128 | Z)): (U128 | Z) => b\n"
      "class C2 is T\n"
      "  new trn create() => None\n"
      "  fun \\noalloc\\ ref m(a: Holder box, b: (U128 | Z)): (U128 | Z) => b\n"
      "primitive P\n"
      "  fun f_noneph(x: (I[Holder trn] trn & J trn & T trn),\n"
      "    h: Holder box): (U128 | Z)\n"
      "  =>\n"
      "    (consume x).m(h, 1)\n"
      "  fun f_eph(x: ((I[Holder trn^] trn & J trn & T trn) | U trn)) =>\n"
      "    @ext(addressof x.m)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + calls;

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C2$ref_m_oQo");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(bool eph_first : {true, false})
  {
    SCOPED_TRACE(std::string(
      "merged iso/iso^ sibling ephemeral methodgroup auto-recover eph_first=") +
      (eph_first ? "true" : "false"));
    std::string calls = eph_first
      ? "    P.f_eph(C2)\n    P.f_noneph(C)\n"
      : "    P.f_noneph(C)\n    P.f_eph(C2)\n";
    std::string src =
      "primitive Z\n"
      "class Holder\n"
      "  new iso create() => None\n"
      "interface I[A: Any #any]\n"
      "  fun ref m(): (U128 | Z) iftype A <: Holder iso^\n"
      "  fun ref m(): (U128 | Z | Holder ref)\n"
      "trait T\n"
      "  fun \\noalloc\\ ref m(): (U128 | Z | Holder ref | String)\n"
      "class C is T\n"
      "  new iso create() => None\n"
      "  fun \\noalloc\\ ref m(): U128 => 1\n"
      "class C2 is T\n"
      "  new iso create() => None\n"
      "  fun \\noalloc\\ ref m(): U128 => 1\n"
      "primitive P\n"
      "  fun f_noneph(x: (I[Holder iso] iso & T iso)):\n"
      "    (U128 | Z | Holder ref)\n"
      "  =>\n"
      "    (consume x).m()\n"
      "  fun f_eph(x: (I[Holder iso^] iso & T iso)): (U128 | Z) =>\n"
      "    x.m()\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + calls;

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C2$ref_m_o");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(bool eph_first : {true, false})
  {
    SCOPED_TRACE(std::string("merged iso/iso^ methodgroup guard eph_first=") +
      (eph_first ? "true" : "false"));
    std::string calls = eph_first
      ? "    P.f_eph(C, Holder)\n    P.f_noneph(C, Holder.make_tag())\n"
      : "    P.f_noneph(C, Holder.make_tag())\n    P.f_eph(C, Holder)\n";
    std::string src =
      "primitive Z\n"
      "class Holder\n"
      "  new iso create() => None\n"
      "  new tag make_tag() => None\n"
      "interface I[A: Any #any]\n"
      "  fun m(a: U128, b: Holder iso): (U128 | Z) iftype A <: Holder iso^\n"
      "  fun m(a: U128, b: (Holder iso | A!)): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ m(a: U128, b: Holder iso): (U128 | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m(a: (U128 | Z), b: Holder tag): (U128 | Z) => a\n"
      "primitive P\n"
      "  fun f_eph(x: (I[Holder iso^] & T), b: Holder iso): (U128 | Z) =>\n"
      "    x.m(1, consume b)\n"
      "  fun f_noneph(x: (I[Holder iso] & T), b: Holder tag): (U128 | Z) =>\n"
      "    x.m(1, b)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + calls;

    opt.release = true;
    TEST_COMPILE(src.c_str());
    auto mod = llvm::unwrap(compile->module);
    auto fn = mod->getFunction("C$box_m_Qoo");
    ASSERT_NE(fn, nullptr);
    EXPECT_FALSE(fn->hasFnAttribute(PONY_ATTR_NOALLOC));
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }

  for(bool eph_first : {true, false})
  {
    SCOPED_TRACE(std::string(
      "merged iso/iso^ non-top method typeparam constraint eph_first=") +
      (eph_first ? "true" : "false"));
    std::string calls = eph_first
      ? "    P.f_eph(C, Holder.make_tag())\n    P.f_noneph(C, Holder)\n"
      : "    P.f_noneph(C, Holder)\n    P.f_eph(C, Holder.make_tag())\n";
    std::string src =
      "primitive Z\n"
      "class Holder\n"
      "  new iso create() => None\n"
      "  new tag make_tag() => None\n"
      "class val Wrap[X: Any #any]\n"
      "  new val create() => None\n"
      "interface I\n"
      "  fun m[A: Wrap[Holder iso^] val](a: U128, b: Holder tag): (U128 | Z)\n"
      "trait T\n"
      "  fun \\noalloc\\ m[A: Any #any](a: U128, b: Holder iso): (U128 | Z)\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ m[A: Any #any](a: (U128 | Z),\n"
      "    b: Holder tag): (U128 | Z)\n"
      "  =>\n"
      "    a\n"
      "primitive P\n"
      "  fun f_eph(x: (I & T), b: Holder tag): (U128 | Z) =>\n"
      "    x.m[Wrap[Holder iso^]](1, b)\n"
      "  fun f_noneph(x: (I & T), b: Holder iso): (U128 | Z) =>\n"
      "    x.m[Wrap[Holder iso]](1, consume b)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n" + calls;

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_FALSE(run_noalloc_check()) << errors_text();
  }
}

TEST_F(NoAllocLTOTest, NoAllocIntersectionCallerRejection)
{
  for(bool bare : {true, false})
  {
    SCOPED_TRACE(std::string("noalloc caller wide (I & T) ") +
      (bare ? "bare" : "non-bare"));
    std::string at = bare ? "@" : "box ";
    std::string src =
      "primitive Z\n"
      "interface I\n"
      "  fun " + at + "m(a: U128, b: (U32 | Z)): U32\n"
      "trait T\n"
      "  fun \\noalloc\\ " + at + "m(a: U128, b: U32): U32\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ " + at + "m(a: (U128 | Z), b: (U32 | Z)): U32 => 1\n"
      "class D is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ " + at + "m(a: (U128 | Z), b: (U32 | Z)): U32 => 2\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: (I & T)): U32 =>\n"
      "    x.m(1, Z)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src.c_str());
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_report("a virtual call that can allocate"))
      << errors_text();
  }

  {
    SCOPED_TRACE("noalloc caller non-bare narrow arg on ((I & T) | U)");
    const char* src =
      "primitive Z\n"
      "interface I\n"
      "  fun box m(a: U128, b: (String | Z)): U32\n"
      "trait T\n"
      "  fun \\noalloc\\ box m(a: U128, b: String): U32\n"
      "trait U\n"
      "  fun \\noalloc\\ box m(a: U128, b: (String | Z)): U32\n"
      "class C is T\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box m(a: (U128 | Z), b: (String | Z)): U32 => 1\n"
      "class D is U\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ box m(a: U128, b: (String | Z)): U32 => 2\n"
      "primitive P\n"
      "  fun \\noalloc\\ f(x: ((I & T) | U)): U32 =>\n"
      "    x.m(1, \"hi\")\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f(C)\n"
      "    P.f(D)";

    opt.release = true;
    TEST_COMPILE(src);
    EXPECT_TRUE(run_noalloc_check());
    EXPECT_TRUE(all_errors_report("a virtual call that can allocate"))
      << errors_text();
  }
}
