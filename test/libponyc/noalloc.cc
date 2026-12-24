#include <gtest/gtest.h>
#include <platform.h>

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
  // method is a subtype of both.
  const char* src =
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
    "  fun \\noalloc\\ f(x: (A & B)): U8 => g[(A & B)](x)\n"
    "  fun g[X: B ref](x: X): U8 => x.m[K2](1)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(C)\n"
    "    P.f(D)";

  opt.release = true;
  TEST_COMPILE(src);
  EXPECT_FALSE(run_noalloc_check()) << errors_text();
}

TEST_F(NoAllocLTOTest, NoAllocBareCallOnUnionWithIntersection)
{
  // Every object has a \noalloc\ method, so the union can't use I's, which
  // isn't \noalloc\.
  const char* src =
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
    "  fun \\noalloc\\ f(x: ((N[U8] & I) | K)): (U8 | None) => x.m(1)\n"
    "\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f(C)\n"
    "    P.f(D)\n"
    "    P.f(K)";

  opt.release = true;
  TEST_COMPILE(src);
  check_small_number_in_object();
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
