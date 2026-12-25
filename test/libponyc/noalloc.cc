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
  void check_small_number_in_object()
  {
    bool violations = run_noalloc_check();

    if(target_is_ilp32(opt.triple))
      EXPECT_TRUE(all_errors_report("a heap allocation")) << errors_text();
    else
      EXPECT_FALSE(violations) << errors_text();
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
  // The compiler picks T's method, which takes a U128, and the call fits it.
  // I's takes an object, so a call with its types would box the argument.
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

  std::string src = types +
    "primitive P\n"
    "  fun \\noalloc\\ f[X: T ref](x: X, y: U128): U128 => x.m(y)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n";

  for(const char* name : {"C", "D", "E", "F", "G"})
    src += std::string("    P.f[(T & I)](") + name + ", 1)\n";

  opt.release = true;
  TEST_COMPILE(src.c_str());
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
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
    check_small_number_in_object();
  }
}

TEST_F(NoAllocLTOTest, NoAllocBareCallWithOtherTupleType)
{
  // The call was checked against I's method. I's and T's methods take different
  // tuple types, but no value has to be boxed for either. With this many types,
  // the call goes through the vtable.
  std::string src =
    "trait T\n"
    "  fun \\noalloc\\ @m(a: (U32, String)): U32\n"

    "trait I\n"
    "  fun @m(a: (U32, Array[U8] val)): U32\n"

    "primitive P\n"
    "  fun \\noalloc\\ f(x: (T & I), y: Array[U8] val): U32 =>\n"
    "    g[(T & I)](x, y)\n"
    "  fun g[X: I ref](x: X, y: Array[U8] val): U32 => x.m((1, y))\n";
  std::string main =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: Array[U8] val = recover Array[U8] end\n";

  for(std::string n : {"1", "2", "3", "4", "5"})
  {
    src += "class C" + n + " is (T & I)\n"
      "  new create() => None\n"
      "  fun \\noalloc\\ @m(a: (U32, (String | Array[U8] val))): U32 => " + n +
      "\n";
    main += "    P.f(C" + n + ", y)\n";
  }

  src += main;
  opt.release = true;
  TEST_COMPILE(src.c_str());
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocBareCallBoxesResultInCaller)
{
  // The call was checked against I's method, but T's types fit it too. The
  // caller boxes the result, and that box doesn't have to be on the heap. A
  // method that returned the box would have to allocate it.
  const char* src =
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
    "  fun \\noalloc\\ f(x: (T & I), a: U64): U64 => g[(T & I)](x, a)\n"
    "  fun g[X: I ref](x: X, a: U64): U64 =>\n"
    "    match x.m(a) | let n: U64 => n else 0 end\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(C, 1)\n"
    "    P.f(D, 1)";

  opt.release = true;
  TEST_COMPILE(src);
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocBareCallWithSmallNumberInTupleArgument)
{
  // The call was checked against I's method and passes a U8. An object's own
  // method takes a (U8 | None).
  const char* src =
    "trait T\n"
    "  fun \\noalloc\\ @m(a: ((U8 | None), String)): U32\n"
    "\n"
    "trait I\n"
    "  fun @m(a: (U8, Array[U8] val)): U32\n"
    "\n"
    "class C is (T & I)\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ @m(a: ((U8 | None), (String | Array[U8] val))): U32 =>\n"
    "    1\n"
    "\n"
    "class D is (T & I)\n"
    "  new create() => None\n"
    "  fun \\noalloc\\ @m(a: ((U8 | None), (String | Array[U8] val))): U32 =>\n"
    "    2\n"
    "\n"
    "primitive P\n"
    "  fun \\noalloc\\ f(x: (T & I), y: Array[U8] val): U32 =>\n"
    "    g[(T & I)](x, y)\n"
    "  fun g[X: I ref](x: X, y: Array[U8] val): U32 => x.m((1, y))\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let y: Array[U8] val = recover Array[U8] end\n"
    "    P.f(C, y)\n"
    "    P.f(D, y)";

  opt.release = true;
  TEST_COMPILE(src);
  check_small_number_in_object();
}

TEST_F(NoAllocLTOTest, NoAllocBareCallWithSmallNumberInTupleResult)
{
  // The call was checked against I's method and gets a (U8 | None). An object's
  // own method returns a U8. Only the objects' own methods are \noalloc\, which
  // is enough when there are few types that the object can have.
  const char* src =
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
    "  fun \\noalloc\\ f(x: (T & I), a: Both): U8 => g[(T & I)](x, a)\n"
    "  fun g[X: I ref](x: X, a: Both): U8 => x.m(a)._2.two()\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(C, Both)\n"
    "    P.f(D, Both)";

  opt.release = true;
  TEST_COMPILE(src);
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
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
  const char* src =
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
    "  fun \\noalloc\\ f(x: (A & B)): U32 => g[(A & B)](x)\n"
    "  fun g[X: B ref](x: X): U32 => x.m(7)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(C)\n"
    "    P.f(D)";

  opt.release = true;
  TEST_COMPILE(src);
  check_small_number_in_object();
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
        "  fun f(x: " + type + "): Any val => x.m((3, 4))\n"
        "  fun g[X: I ref](x: X): Any val => x.m((3, 4))";

      opt.release = true;
      TEST_COMPILE(src.c_str());
      check_small_number_in_object();
    }
  }
}

TEST_F(NoAllocLTOTest, NoAllocBareCallWithTypesOfOtherIntersectionMember)
{
  // The call was checked against I's method, which returns an object, so the
  // U128 result has to be boxed. That is an error only in a \noalloc\ caller.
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

  std::string bad = std::string(types) +
    "  fun \\noalloc\\ f(x: (I & T)): Any val => x.m(1)";

  opt.release = true;
  TEST_COMPILE(bad.c_str());
  EXPECT_TRUE(run_noalloc_check());
  // A 32-bit target also allocates a box for the U8 argument, and that's what
  // the check reports there.
  EXPECT_TRUE(all_errors_report(target_is_ilp32(opt.triple) ?
    "a heap allocation" : "a virtual call that can allocate")) <<
    errors_text();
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
    "    | let y: (I & T) => y.m(1, 2)\n"
    "    end\n"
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
      "  fun run(x: " + std::string(type) + "): (U128 | String) => x.m(1)\n"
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
