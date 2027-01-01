#include <gtest/gtest.h>
#include <platform.h>

#include "util.h"

#include "llvm_config_begin.h"

#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/IR/Module.h>

#include "llvm_config_end.h"

#include <algorithm>
#include <ostream>
#include <set>
#include <string>
#include <vector>

// A local has no lifetime markers. Codegen generates the paths through a
// method one after another, so a marker that it generates on one path can be
// missing or wrong on another. Then LLVM can give two locals that are in use
// the same stack slot. In most of these programs, more than one path declares,
// assigns or consumes a local. In the others, a pointer to a local is used
// after the local's scope ends.

namespace
{
  struct LocalStorageProgram
  {
    const char* name;
    // The module must have an alloca for each of these locals.
    std::vector<const char*> locals;
    const char* src;
    // How many locals the program's array literals make, if it is about them.
    size_t array_literals = 0;
  };

  void PrintTo(const LocalStorageProgram& program, std::ostream* out)
  {
    *out << program.name;
  }
}

class CodegenLocalStorageTest : public PassTest,
  public testing::WithParamInterface<LocalStorageProgram>
{};

TEST_P(CodegenLocalStorageTest, LocalsHaveNoLifetimeMarkers)
{
  DO(test_compile(GetParam().src, "ir"));

  auto* module = llvm::unwrap(compile->module);
  std::set<std::string> allocas;

  for(auto& function : *module)
  {
    for(auto& inst : llvm::instructions(function))
    {
      if(llvm::isa<llvm::AllocaInst>(inst))
        allocas.insert(inst.getName().str());

      auto* marker = llvm::dyn_cast<llvm::LifetimeIntrinsic>(&inst);
      if(marker == nullptr)
        continue;

      // A frame that holds the roots of a collecting call has markers. It is
      // not a local.
      llvm::StringRef name = marker->getArgOperand(0)->getName();
      EXPECT_TRUE(name.starts_with("gc_frame")) << name.str() << " in "
        << function.getName().str();
    }
  }

  for(const char* local : GetParam().locals)
    EXPECT_EQ(allocas.count(local), 1u) << local;

  if(GetParam().array_literals > 0)
  {
    // The name of a local that an array literal makes starts with `$`.
    auto count = std::count_if(allocas.begin(), allocas.end(),
      [](const std::string& name) { return name[0] == '$'; });
    EXPECT_EQ((size_t)count, GetParam().array_literals);
  }
}

INSTANTIATE_TEST_SUITE_P(Programs, CodegenLocalStorageTest, testing::Values(
  LocalStorageProgram{"IfBranchesAssign",
    {"x"},
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"
    "  fun run(b: Bool): U64 =>\n"
    "    var x: U64\n"
    "    if b then x = 1 else x = 2 end\n"
    "    x"},
  LocalStorageProgram{"IfBranchConsumesAndReturnsBeforeDestructiveRead",
    {"x"},
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"
    "  fun run(b: Bool): U64 =>\n"
    "    var x: U64 = 1\n"
    "    if b then let y = consume x; return y end\n"
    "    let old = (x = 2)\n"
    "    old + x"},
  LocalStorageProgram{"MatchCasesAssign",
    {"x"},
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"
    "  fun run(b: Bool): U64 =>\n"
    "    var x: U64\n"
    "    match b\n"
    "    | true => x = 1\n"
    "    else\n"
    "      x = 2\n"
    "    end\n"
    "    x"},
  LocalStorageProgram{"TryElseAndThenAssign",
    {"x", "y"},
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"
    "  fun run(b: Bool): U64 =>\n"
    "    var x: U64\n"
    "    var y: U64 = 0\n"
    "    try\n"
    "      if b then error end\n"
    "      x = 1\n"
    "    else\n"
    "      x = 2\n"
    "    then\n"
    "      y = 3\n"
    "    end\n"
    "    x + y"},
  LocalStorageProgram{"WhileBodyAndElseAssign",
    {"x"},
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"
    "  fun run(b: Bool): U64 =>\n"
    "    var x: U64 = 0\n"
    "    consume x\n"
    "    while b do\n"
    "      x = 1\n"
    "      break\n"
    "    else\n"
    "      x = 2\n"
    "    end\n"
    "    x"},
  LocalStorageProgram{"WhileConditionShortCircuitDeclares",
    {"x"},
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"
    "  fun run(b: Bool): U64 =>\n"
    "    var n: U64 = 0\n"
    "    while (not b) or (let x: U64 = n; x < 3) do\n"
    "      n = n + 1\n"
    "    end\n"
    "    n"},
  LocalStorageProgram{"RepeatBodyAndElseAssign",
    {"x"},
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"
    "  fun run(b: Bool): U64 =>\n"
    "    var x: U64\n"
    "    repeat\n"
    "      if b then continue end\n"
    "      x = 1\n"
    "      break\n"
    "    until true else\n"
    "      x = 2\n"
    "    end\n"
    "    x"},
  LocalStorageProgram{"ShortCircuitConsumesAndAssigns",
    {"x"},
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"
    "  fun run(b: Bool): U64 =>\n"
    "    var x: U64 = 1\n"
    "    if b or (let y = consume x; x = y + 1; true) then x else 0 end"},
  LocalStorageProgram{"DisposingBlockThatCanError",
    {"x"},
    "class R\n"
    "  new create() => None\n"
    "  fun ref dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"
    "  fun run(b: Bool): U64 =>\n"
    "    var x: U64\n"
    "    try\n"
    "      with r = R do\n"
    "        if b then error end\n"
    "        x = 1\n"
    "      end\n"
    "    else\n"
    "      x = 2\n"
    "    end\n"
    "    x"},
  LocalStorageProgram{"RepeatConditionDeclaresAfterContinue",
    {"y"},
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"
    "  fun run(b: Bool): U64 =>\n"
    "    var n: U64 = 0\n"
    "    repeat\n"
    "      n = n + 1\n"
    "      if b then continue end\n"
    "    until let y: U64 = n; y == 3 end\n"
    "    n"},
  LocalStorageProgram{"MatchTupleElementThatCannotMatch",
    {"a", "b"},
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    _direct[Bool]((1, true))\n"
    "    _nested[Bool]((1, (2, true)))\n"
    "  fun _direct[A: Any val](x: (U32, A)): U32 =>\n"
    "    match x\n"
    "    | (let a: U32, let s: String) =>\n"
    "      let _ = s\n"
    "      a\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun _nested[A: Any val](x: ((U32, (U32, A)) | None)): U32 =>\n"
    "    match x\n"
    "    | (let a: U32, (let b: U32, let s: String)) =>\n"
    "      let _ = (a, s)\n"
    "      b\n"
    "    else\n"
    "      0\n"
    "    end"},
  LocalStorageProgram{"UnionTupleDestructureWithAReturnInATarget",
    {"y"},
    "class Holder\n"
    "  var x: U32 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    run[U32](h, (U32(1), U32(2)))\n"
    "    run[String](h, (U32(1), U64(2)))\n"
    "  fun run[A](h: Holder, t: ((U32, U32) | (U32, U64)))\n"
    "    : (U32, (U32 | U64))\n"
    "  =>\n"
    "    var y: (U32 | U64) = U32(2)\n"
    "    ((iftype A <: U32 then return (U32(0), U32(0)) else h end).x, y) = t"},
  LocalStorageProgram{"SubExpressionLocalUsedByTheCall",
    {"e"},
    "use @frexp[F64](value: F64, exponent: Pointer[U32])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @frexp(8.0, var e: U32 = 0; addressof e)"},
  LocalStorageProgram{"FieldInitialiserLocalUsedByTheConstructorBody",
    {"e"},
    "use @memcpy[Pointer[U32]](dst: Pointer[U32], src: Pointer[U32],\n"
    "  n: USize)\n"
    "class Foo\n"
    "  let p: Pointer[U32] =\n"
    "    (var e: U32 = 7; @memcpy(addressof e, addressof e, USize(0)))\n"
    "  new create() =>\n"
    "    @memcpy(p, p, USize(0))\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo"},
  LocalStorageProgram{"LiteralFieldInitialiserLocalUsedByALaterCall",
    {"e"},
    "use @memcpy[Pointer[U32]](dst: Pointer[U32], src: Pointer[U32],\n"
    "  n: USize)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      let p: Pointer[U32] =\n"
    "        (var e: U32 = 7; @memcpy(addressof e, addressof e, USize(0)))\n"
    "    end\n"
    "    @memcpy(o.p, o.p, USize(0))"},
  LocalStorageProgram{"SubExpressionLocalUsedAfterAContinue",
    {"e"},
    "use @memcpy[Pointer[U32]](dst: Pointer[U32], src: Pointer[U32],\n"
    "  n: USize)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var p = Pointer[U32]\n"
    "    var again = true\n"
    "    while again do\n"
    "      again = false\n"
    "      (var e: U32 = 7\n"
    "      p = @memcpy(addressof e, addressof e, USize(0))\n"
    "      continue)\n"
    "    end\n"
    "    @memcpy(p, p, USize(0))"},
  LocalStorageProgram{"SubExpressionLocalUsedAfterABreak",
    {"e"},
    "use @memcpy[Pointer[U32]](dst: Pointer[U32], src: Pointer[U32],\n"
    "  n: USize)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var p = Pointer[U32]\n"
    "    while true do\n"
    "      (var e: U32 = 7\n"
    "      p = @memcpy(addressof e, addressof e, USize(0))\n"
    "      break)\n"
    "    end\n"
    "    @memcpy(p, p, USize(0))"},
  LocalStorageProgram{"UnionTupleDestructure",
    {"la", "lb"},
    "actor Main\n"
    "  fun mk(n: U8): ((U32, U32) | (I32, I32) | (U64, U64)) =>\n"
    "    match n\n"
    "    | 0 => (U32(1), U32(2))\n"
    "    | 1 => (I32(3), I32(4))\n"
    "    else\n"
    "      (U64(5), U64(6))\n"
    "    end\n"
    "  new create(env: Env) =>\n"
    "    var n: U8 = 0\n"
    "    (let la, var lb) = mk(n)\n"
    "    la\n"
    "    lb"},
  LocalStorageProgram{"UnionTupleDestructurePreviouslyConsumedVar",
    {"a", "live", "b"},
    "actor Main\n"
    "  fun mk(b: Bool): ((U32, U32, U32) | (I32, I32, I32)) =>\n"
    "    if b then (U32(1), U32(2), U32(3)) else (I32(4), I32(5), I32(6)) end\n"
    "  new create(env: Env) =>\n"
    "    var flag = true\n"
    "    var a: (U32 | I32) = U32(0)\n"
    "    var live: (U32 | I32) = U32(7)\n"
    "    let consumed = consume a\n"
    "    consumed\n"
    "    (a, live, let b) = mk(flag)\n"
    "    a\n"
    "    live\n"
    "    b"},
  LocalStorageProgram{"WhileConditionLocalUsedInElse",
    {"x", "b"},
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(3)\n"
    "  fun run(init: U64): U64 =>\n"
    "    var n: U64 = init\n"
    "    while let x: U64 = n; x > 0 do\n"
    "      let b: U64 = x\n"
    "      n = n - 1\n"
    "      b\n"
    "    else\n"
    "      x\n"
    "    end"},
  LocalStorageProgram{"WhileConditionLocalUsedInElseAfterBreak",
    {"x"},
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(3)\n"
    "  fun run(init: U64): U64 =>\n"
    "    var n: U64 = init\n"
    "    while let x: U64 = n; if x == 1 then break end; x > 0 do\n"
    "      n = n - 1\n"
    "      x\n"
    "    else\n"
    "      x\n"
    "    end"},
  LocalStorageProgram{"WhileConditionLocalWithTryUsedInElse",
    {"x"},
    "actor Main\n"
    "  fun _check(v: U64): Bool ? =>\n"
    "    if v == 0 then error end\n"
    "    v > 1\n"
    "  new create(env: Env) =>\n"
    "    run(3)\n"
    "  fun run(init: U64): U64 =>\n"
    "    var n: U64 = init\n"
    "    try\n"
    "      while let x: U64 = n; try _check(x)? else _check(0)? end do\n"
    "        n = n - 1\n"
    "        x\n"
    "      else\n"
    "        x\n"
    "      end\n"
    "    else\n"
    "      0\n"
    "    end"},
  LocalStorageProgram{"WhileConditionLocalWithPartialCallUsedInElse",
    {"x", "n"},
    "actor Main\n"
    "  fun _check(v: U64): Bool ? =>\n"
    "    if v == 0 then error end\n"
    "    v > 1\n"
    "  new create(env: Env) =>\n"
    "    run(3)\n"
    "  fun run(init: U64): U64 =>\n"
    "    var n: U64 = init\n"
    "    try\n"
    "      while let x: U64 = n; _check(x)? do\n"
    "        n = n - 1\n"
    "        x\n"
    "      else\n"
    "        x\n"
    "      end\n"
    "    else\n"
    "      n\n"
    "    end"},
  LocalStorageProgram{"WhileConditionLocalWithContinue",
    {"x"},
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(3)\n"
    "  fun run(init: U64): U64 =>\n"
    "    var n: U64 = init\n"
    "    while let x: U64 = n; x > 0 do\n"
    "      n = n - 1\n"
    "      if x == 2 then continue end\n"
    "      x\n"
    "    else\n"
    "      x\n"
    "    end"},
  LocalStorageProgram{"WhileConditionUninitializedVar",
    {"x"},
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(3)\n"
    "  fun run(init: U64): U64 =>\n"
    "    var n: U64 = init\n"
    "    while var x: U64; n > 0 do\n"
    "      n = n - 1\n"
    "      x = n\n"
    "      x\n"
    "    else\n"
    "      x = 9\n"
    "      x\n"
    "    end"},
  LocalStorageProgram{"WhileConditionLocalConsumedBeforeValueBreak",
    {"a"},
    "class K\n"
    "  var v: U64 = 1\n"
    "primitive P\n"
    "  fun k(a: K iso): U64 => a.v\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(false, true)\n"
    "  fun run(c: Bool, d: Bool): U64 =>\n"
    "    while let a: K iso = K; if c then break P.k(consume a) end; d do\n"
    "      0\n"
    "    else\n"
    "      P.k(consume a)\n"
    "    end"},
  LocalStorageProgram{"WhileConditionLocalAfterConditionalBreak",
    {"x"},
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"
    "  fun run(c: Bool): U64 =>\n"
    "    while if c then break end; let x: U64 = 1; false do\n"
    "      x\n"
    "    else\n"
    "      0\n"
    "    end"},
  LocalStorageProgram{"WhileConditionArrayLiteralAfterConditionalBreak",
    {},
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"
    "  fun run(c: Bool) =>\n"
    "    while if c then break end; [as U8: 1] is [as U8: 2] do\n"
    "      None\n"
    "    else\n"
    "      None\n"
    "    end", 2},
  LocalStorageProgram{"IfConditionUninitializedVarAndConsume",
    {"x", "a", "b", "tb"},
    "class K\n"
    "  var v: U64 = 1\n"
    "primitive P\n"
    "  fun k(a: K iso): U64 => a.v\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"
    "  fun run(c: Bool): U64 =>\n"
    "    var i: U64 = 0\n"
    "    var acc: U64 = 0\n"
    "    while i < 2 do\n"
    "      i = i + 1\n"
    "      let r1: U64 = if var x: U64; c then x = 1; x else x = 2; x end\n"
    "      let r2: U64 =\n"
    "        if let a: K iso = K; c then\n"
    "          let tb: U64 = P.k(consume a)\n"
    "          tb\n"
    "        else\n"
    "          P.k(consume a)\n"
    "        end\n"
    "      let r3: U64 =\n"
    "        if let b: K iso = K; c then\n"
    "          P.k(consume b)\n"
    "        else\n"
    "          0\n"
    "        end\n"
    "      acc = acc + r1 + r2 + r3\n"
    "    end\n"
    "    acc"},
  LocalStorageProgram{"IfConditionShortCircuitTryElseIfAndConstant",
    {"x", "a", "y", "e", "z"},
    "class K\n"
    "  var v: U64 = 1\n"
    "primitive P\n"
    "  fun k(a: K iso): U64 => a.v\n"
    "actor Main\n"
    "  fun _ok(c: Bool): Bool ? =>\n"
    "    if c then true else error end\n"
    "  new create(env: Env) =>\n"
    "    run(true, false)\n"
    "  fun run(c: Bool, d: Bool): U64 =>\n"
    "    var i: U64 = 0\n"
    "    var acc: U64 = 0\n"
    "    while i < 2 do\n"
    "      i = i + 1\n"
    "      let r1: U64 =\n"
    "        if var x: U64; c and (x = 1; true) then x = 1; x else x = 2; x end\n"
    "      let r2: U64 =\n"
    "        try\n"
    "          if\n"
    "            let a: K iso = K\n"
    "            try _ok(c)? else _ok(d)? end\n"
    "            let y: U64 = 2\n"
    "            y == 2\n"
    "          then\n"
    "            P.k(consume a) + y\n"
    "          elseif let e: U64 = 4; d then\n"
    "            P.k(consume a) + e\n"
    "          else\n"
    "            P.k(consume a)\n"
    "          end\n"
    "        else\n"
    "          0\n"
    "        end\n"
    "      let r3: U64 =\n"
    "        if let z: U64 = 7; true then z else z end\n"
    "      acc = acc + r1 + r2 + r3\n"
    "    end\n"
    "    acc"},
  LocalStorageProgram{"ParenthesizedSubExprInCondition",
    {"s"},
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"
    "  fun run(c: Bool): U64 =>\n"
    "    if (var s: U64 = 0; if c then s = 1 end; s == 1) then\n"
    "      1\n"
    "    else\n"
    "      0\n"
    "    end"},
  LocalStorageProgram{"ConditionUnionTupleDestructure",
    {"a", "b", "wa", "wb", "ma", "mb"},
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run((U32(1), U32(2)), false)\n"
    "  fun run(u: ((U32, U32) | (U64, U64)), cond: Bool): U64 =>\n"
    "    let r1: U64 =\n"
    "      if (let a: (U32 | U64), let b: (U32 | U64)) = u; cond then\n"
    "        match a\n"
    "        | let x: U32 => U64(1)\n"
    "        | let x: U64 => x\n"
    "        end\n"
    "      else\n"
    "        match b\n"
    "        | let x: U32 => U64(2)\n"
    "        | let x: U64 => x\n"
    "        end\n"
    "      end\n"
    "    let r2: U64 =\n"
    "      while (let wa: (U32 | U64), let wb: (U32 | U64)) = u; cond do\n"
    "        match wa\n"
    "        | let x: U32 => U64(3)\n"
    "        | let x: U64 => x\n"
    "        end\n"
    "      else\n"
    "        match wb\n"
    "        | let x: U32 => U64(4)\n"
    "        | let x: U64 => x\n"
    "        end\n"
    "      end\n"
    "    let r3: U64 =\n"
    "      match U64(1)\n"
    "      | let v: U64 if\n"
    "        (let ma: (U32 | U64), let mb: (U32 | U64)) = u; cond\n"
    "      =>\n"
    "        match ma\n"
    "        | let x: U32 => v + 1\n"
    "        | let x: U64 => x + v\n"
    "        end\n"
    "      else\n"
    "        0\n"
    "      end\n"
    "    r1 + r2 + r3"},
  LocalStorageProgram{"MatchGuardLocal",
    {"gx", "ga", "gl", "v1", "body_local"},
    "class K\n"
    "  var v: U64 = 1\n"
    "primitive P\n"
    "  fun k(a: K iso): U64 => a.v\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(false, 5)\n"
    "  fun run(c: Bool, n: U64): U64 =>\n"
    "    let r1: U64 =\n"
    "      match n\n"
    "      | let v1: U64 if\n"
    "        var gx: U64\n"
    "        if c then gx = v1 else gx = 2 end\n"
    "        gx == 5\n"
    "      =>\n"
    "        let body_local: U64 = gx + 1\n"
    "        body_local\n"
    "      else\n"
    "        0\n"
    "      end\n"
    "    let r2: U64 =\n"
    "      match n\n"
    "      | let v2: U64 if var ga: K iso = K; v2 == 5 =>\n"
    "        if c then P.k(consume ga) else ga = K; ga.v end\n"
    "      else\n"
    "        0\n"
    "      end\n"
    "    var i: U64 = 0\n"
    "    var r3: U64 = 0\n"
    "    while i < 2 do\n"
    "      i = i + 1\n"
    "      r3 = r3 +\n"
    "        match i\n"
    "        | let v3: U64 if let gl: U64 = v3 + 2; gl == 100 => gl\n"
    "        else 0 end\n"
    "    end\n"
    "    r1 + r2 + r3"},
  LocalStorageProgram{"UnionTupleDestructureRepeatedTargetAndReceiverConsume",
    {"a", "y", "la"},
    "class Token\n"
    "class Holder\n"
    "  var f: (U32 | I32) = U32(0)\n"
    "actor Main\n"
    "  let _h: Holder = Holder\n"
    "  fun mk(b: Bool): ((U32, U32) | (I32, I32)) =>\n"
    "    if b then (U32(1), U32(2)) else (I32(3), I32(4)) end\n"
    "  fun ref steal(t: Token iso): Holder ref =>\n"
    "    t\n"
    "    _h\n"
    "  fun ref repeated(b: Bool): (U32 | I32) =>\n"
    "    var a: (U32 | I32) = U32(0)\n"
    "    consume a\n"
    "    (a, a) = mk(b)\n"
    "    a\n"
    "  fun ref recv_consume(b: Bool): (U32 | I32) =>\n"
    "    let y: Token iso = recover Token end\n"
    "    (steal(consume y).f, let la) = mk(b)\n"
    "    la\n"
    "  new create(env: Env) =>\n"
    "    var flag = true\n"
    "    repeated(flag)\n"
    "    recv_consume(flag)"},
  LocalStorageProgram{"UnionTupleDestructureNested",
    {"la", "lb", "lc"},
    "type Inner is ((U32, U32) | (I32, I32))\n"
    "type Outer is ((U32, Inner) | (I32, Inner))\n"
    "actor Main\n"
    "  fun mk_inner(b: Bool): Inner =>\n"
    "    if b then (U32(1), U32(2)) else (I32(3), I32(4)) end\n"
    "  fun mk_outer(b: Bool): Outer =>\n"
    "    if b then (U32(10), mk_inner(b)) else (I32(20), mk_inner(b)) end\n"
    "  new create(env: Env) =>\n"
    "    var flag = true\n"
    "    (let la, (let lb, let lc)) = mk_outer(flag)\n"
    "    la\n"
    "    lb\n"
    "    lc"},
  LocalStorageProgram{"UnionTupleDestructureNestedScopeOuterLocals",
    {"outer_consumed", "outer_live", "outer_untouched", "outer_tok"},
    "class Token\n"
    "class Holder\n"
    "  var f: (U32 | I32) = U32(0)\n"
    "actor Main\n"
    "  let _h: Holder = Holder\n"
    "  fun mk(b: Bool): ((U32, U32, U32) | (I32, I32, I32)) =>\n"
    "    if b then (U32(1), U32(2), U32(3)) else (I32(4), I32(5), I32(6)) end\n"
    "  fun ref steal(t: Token iso): Holder ref =>\n"
    "    t\n"
    "    _h\n"
    "  fun ref run(b: Bool): (U32 | I32) =>\n"
    "    var outer_consumed: (U32 | I32) = U32(0)\n"
    "    var outer_live: (U32 | I32) = U32(7)\n"
    "    let outer_untouched: U32 = 9\n"
    "    let outer_tok: Token iso = recover Token end\n"
    "    consume outer_consumed\n"
    "    if true then\n"
    "      (outer_consumed, outer_live, steal(consume outer_tok).f) = mk(b)\n"
    "      outer_consumed\n"
    "      outer_live\n"
    "    else\n"
    "      return outer_untouched\n"
    "    end\n"
    "    outer_untouched\n"
    "  new create(env: Env) =>\n"
    "    var flag = true\n"
    "    run(flag)"},
  LocalStorageProgram{"DynamicTupleMatchCapture",
    {"a", "b", "na", "nb", "nc"},
    "actor Main\n"
    "  fun flat(v: ((U32, U32) | (I32, I32) | None)): U32 =>\n"
    "    match v\n"
    "    | (let a: U32, let b: U32) =>\n"
    "      b\n"
    "      a\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  fun nested(v: (((U32, U32), U32) | ((I32, I32), I32) | None)): U32 =>\n"
    "    match v\n"
    "    | ((let na: U32, let nb: U32), let nc: U32) =>\n"
    "      nb\n"
    "      nc\n"
    "      na\n"
    "    else\n"
    "      0\n"
    "    end\n"
    "  new create(env: Env) =>\n"
    "    var flag = true\n"
    "    flat(if flag then (U32(1), U32(2)) else None end)\n"
    "    nested(if flag then ((U32(1), U32(2)), U32(3)) else None end)"},
  LocalStorageProgram{"MatchTupleInAnotherLayout",
    {"a", "p"},
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let u: ((U64 | None), Bool) = (U64(1), true)\n"
    "    _run[((U64 | None), Bool)]((1, u))\n"
    "  fun _run[A: Any val](x: (U32, A)): U32 =>\n"
    "    match x\n"
    "    | (let a: U32, let p: ((U64, Bool) | (None, Bool))) => a\n"
    "    else\n"
    "      0\n"
    "    end"},
  LocalStorageProgram{"MatchTupleInAnotherLayoutValuePattern",
    {"a"},
    "class Probe\n"
    "  fun box eq(that: ((U64, Bool) | (None, Bool))): Bool => true\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let u: ((U64 | None), Bool) = (U64(1), true)\n"
    "    _run[((U64 | None), Bool)]((1, u))\n"
    "  fun _run[A: Any val](x: (U32, A)): U32 =>\n"
    "    match x\n"
    "    | (let a: U32, Probe) => a\n"
    "    else\n"
    "      0\n"
    "    end"}),
  [](const testing::TestParamInfo<LocalStorageProgram>& info)
  {
    return std::string(info.param.name);
  });
