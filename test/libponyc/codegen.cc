#include <gtest/gtest.h>
#include <platform.h>

#include <codegen/gentype.h>

#include "util.h"

#include <codegen/genexe.h>
#include <codegen/gencshim.h>
#include <codegen/genopt.h>
#include <ast/error.h>

#ifdef PLATFORM_IS_POSIX_BASED
#include <llvm-c/Core.h>
#include <climits>
#include <string>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include <ftw.h>
#include <cstdlib>
#endif

#include "llvm_config_begin.h"

#include <llvm/IR/CFG.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/IR/Intrinsics.h>
#include <llvm/IR/Module.h>
#include <llvm/MC/MCSubtargetInfo.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/TargetParser/Triple.h>
#include <memory>

#include "llvm_config_end.h"

#include <set>
#include <utility>
#include <vector>

#define TEST_COMPILE(src) DO(test_compile(src, "ir"))
#define TEST_ERROR(src) DO(test_error(src, "ir"))


class CodegenTest : public PassTest
{
};


TEST_F(CodegenTest, PackedStructIsPacked)
{
  const char* src =
    "struct \\packed\\ Foo\n"
    "  var a: U8 = 0\n"
    "  var b: U32 = 0\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo";

  TEST_COMPILE(src);

  reach_t* reach = compile->reach;
  reach_type_t* foo = reach_type_name(reach, "Foo", &opt);
  ASSERT_TRUE(foo != NULL);

  LLVMTypeRef type = ((compile_type_t*)foo->c_type)->structure;
  ASSERT_TRUE(LLVMIsPackedStruct(type));
}


TEST_F(CodegenTest, NonPackedStructIsntPacked)
{
  const char* src =
    "struct Foo\n"
    "  var a: U8 = 0\n"
    "  var b: U32 = 0\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo";

  TEST_COMPILE(src);

  reach_t* reach = compile->reach;
  reach_type_t* foo = reach_type_name(reach, "Foo", &opt);
  ASSERT_TRUE(foo != NULL);

  LLVMTypeRef type = ((compile_type_t*)foo->c_type)->structure;
  ASSERT_TRUE(!LLVMIsPackedStruct(type));
}

TEST_F(CodegenTest, BoxBoolAsUnionIntoTuple)
{
  // From #2191
  const char* src =
    "type U is (Bool | C)\n"

    "class C\n"
    "  fun apply(): (I32, U) =>\n"
    "    (0, false)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C()";

  TEST_COMPILE(src);

  ASSERT_TRUE(compile != NULL);
}

TEST_F(CodegenTest, UnionOfTuplesToTuple)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: ((Main, Env) | (Env, Main)) = (this, env)\n"
    "    let b: ((Main | Env), (Main | Env)) = a";

  TEST_COMPILE(src);
}


TEST_F(CodegenTest, ViewpointAdaptedFieldReach)
{
  // From issue #2238
  const char* src =
    "class A\n"
    "class B\n"
    "  var f: (A | None) = None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let l = B\n"
    "    l.f = A";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, DoNotOptimiseApplyPrimitive)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    DoNotOptimise[I64](0)";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, DoNotOptimiseCallsCanReadAndWriteAnyMemory)
{
  // observe() must keep the stores to an object that apply marks. After
  // apply, that object is in LLVM's `other` location, so every inline-asm call
  // must be able to read and write `other` memory.
  const char* src =
    "class Cell\n"
    "  var x: U64 = 0\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: Cell ref = Cell\n"
    "    DoNotOptimise[Cell](c)\n"
    "    DoNotOptimise[U64](c.x)\n"
    "    c.x = 1\n"
    "    DoNotOptimise.observe()";

  TEST_COMPILE(src);

  std::vector<llvm::CallBase*> object_calls;
  std::vector<llvm::CallBase*> number_calls;
  std::vector<llvm::CallBase*> observe_calls;
  // Each package has its own module, so look in all of them.
  for(size_t i = 0; i < compile->per_module_count; i++)
    for(auto& function : *llvm::unwrap(compile->per_module_states[i].module))
    {
      if(!function.getName().starts_with("DoNotOptimise_"))
        continue;
      for(auto& block : function)
        for(auto& inst : block)
          if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
            if(call->isInlineAsm())
            {
              if(call->arg_empty())
                observe_calls.push_back(call);
              else if(call->getArgOperand(0)->getType()->isPointerTy())
                object_calls.push_back(call);
              else
                number_calls.push_back(call);
            }
    }

  ASSERT_FALSE(object_calls.empty());
  ASSERT_FALSE(number_calls.empty());
  ASSERT_FALSE(observe_calls.empty());

  std::vector<std::pair<const char*, llvm::CallBase*>> calls;
  for(auto* call : object_calls)
    calls.push_back({"apply with an object", call});
  for(auto* call : number_calls)
    calls.push_back({"apply with a number", call});
  for(auto* call : observe_calls)
    calls.push_back({"observe", call});
  for(auto& [name, call] : calls)
  {
    if(!call->arg_empty())
      EXPECT_FALSE(call->paramHasAttr(0, llvm::Attribute::ReadOnly)) << name;
    auto other = call->getMemoryEffects().getModRef(llvm::IRMemLocation::Other);
    EXPECT_TRUE(llvm::isModSet(other)) << name;
    EXPECT_TRUE(llvm::isRefSet(other)) << name;
  }
}


TEST_F(CodegenTest, RecoverCast)
{
  // From issue #2639
  const char* src =
    "class A\n"
    "  new create() => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: ((None, None) | (A iso, None)) =\n"
    "      if false then\n"
    "        (None, None)\n"
    "      else\n"
    "        recover (A, None) end\n"
    "      end";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, VariableDeclNestedTuple)
{
  // From issue #2662
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let array = Array[((U8, U8), U8)]\n"
    "    for ((a, b), c) in array.values() do\n"
    "      None\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, TupleRemoveUnreachableBlockInLoop)
{
  // From issue #2760
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var token = U8(1)\n"
    "    repeat\n"
    "      (token, let source) = (U8(1), U8(2))\n"
    "    until token == 2 end";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, TupleRemoveUnreachableBlock)
{
  // From issue #2735
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    if true then\n"
    "      (let f, let g) = (U8(2), U8(3))\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, TupleAssignTypeAliasUnionOfTuples)
{
  const char* src =
    "type PairU is ((U32, U32) | (I32, I32))\n"

    "actor Main\n"
    "  fun mk(b: Bool): PairU =>\n"
    "    if b then (U32(1), U32(2)) else (I32(3), I32(4)) end\n"

    "  new create(env: Env) =>\n"
    "    var a: (U32 | I32) = U32(0)\n"
    "    var b: (U32 | I32) = U32(0)\n"
    "    (a, b) = mk(true)";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, TupleAssignValueUsedUnionOfTuplesWithBool)
{
  const char* src =
    "class Holder\n"
    "  var f: Bool = true\n"

    "actor Main\n"
    "  fun mk(b: Bool): ((Bool, U32) | (Bool, I32)) =>\n"
    "    if b then (false, U32(1)) else (true, I32(2)) end\n"

    "  new create(env: Env) =>\n"
    "    let h1 = Holder\n"
    "    let h2 = Holder\n"
    "    var v: (U32 | I32) = U32(0)\n"
    "    var pick = true\n"
    "    (let old_f, let old_v) =\n"
    "      (((if pick then h1 else h2 end).f, v) = mk(true))";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, TupleAssignTypedDontCare)
{
  const char* src =
    "actor Main\n"
    "  fun mk(b: Bool): ((U32, U32) | (I32, U32)) =>\n"
    "    if b then (U32(1), U32(2)) else (I32(3), U32(4)) end\n"

    "  new create(env: Env) =>\n"
    "    var x: U32 = 0\n"
    "    (let _: (U32 | None), x) = (U32(1), U32(2))\n"
    "    (let _: ((U32 | I32), U32), x) = (mk(true), U32(5))";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, RedundantUnionInForLoopIteratorValueType)
{
  // From issue #2736
  const char* src =
    "type T is (U8 | U8)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i = I\n"
    "    for m in i do\n"
    "      None\n"
    "    end\n"

    "class ref I is Iterator[T]\n"
    "  new create() => None\n"
    "  fun ref has_next(): Bool => false\n"
    "  fun ref next(): T ? => error";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, WhileLoopBreakOnlyValueNeeded)
{
  // From issue #2788
  const char* src =
    "actor Main\n"
      "new create(env: Env) =>\n"
        "let x = while true do break true else false end\n"
        "if x then None end";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, WhileLoopBreakOnlyInBranches)
{
  // From issue #2788
  const char* src =
    "actor Main\n"
      "new create(env: Env) =>\n"
        "while true do\n"
          "if true then\n"
            "break None\n"
          "else\n"
            "break\n"
          "end\n"
        "else\n"
          "return\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, RepeatLoopBreakOnlyValueNeeded)
{
  // From issue #2788
  const char* src =
    "actor Main\n"
      "new create(env: Env) =>\n"
        "let x = repeat break true until false else false end\n"
        "if x then None end";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, RepeatLoopBreakOnlyInBranches)
{
  // From issue #2788
  const char* src =
    "actor Main\n"
      "new create(env: Env) =>\n"
        "repeat\n"
          "if true then\n"
            "break None\n"
          "else\n"
            "break\n"
          "end\n"
        "until\n"
          "false\n"
        "else\n"
          "return\n"
        "end";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, RepeatLoopElseClauseJumpsAway)
{
  // From issue #3326
  // The else clause `error` jumps away and so has no type. gen_repeat must not
  // try to reify that absent type, which previously crashed the compiler.
  const char* src =
    "actor Main\n"
      "new create(env: Env) =>\n"
        "try let x: U8 = repeat 1 until false else error end end";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, RepeatLoopWithoutElseHasBodyType)
{
  // From issue #7410
  // No continue, and no break without a value, targets either loop, so None
  // isn't part of either loop's type.
  const char* src =
    "actor Main\n"
      "fun f(): U32 =>\n"
        "repeat U32(1) until true end\n"
      "fun g(c: Bool): U32 =>\n"
        "repeat\n"
          "if c then break U32(2) end\n"
          "U32(1)\n"
        "until true end\n"
      "new create(env: Env) =>\n"
        "f(); g(true)";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, RepeatLoopWithoutElseInTraitAndGenericMethod)
{
  // The else clause's mark has to survive the copy of a trait's method and
  // the reification of a generic one.
  const char* src =
    "trait T\n"
      "fun f(): U32 =>\n"
        "repeat U32(1) until true end\n"
    "class C is T\n"
    "primitive G\n"
      "fun g[A: Any val](a: A): A =>\n"
        "repeat a until true end\n"
    "actor Main\n"
      "new create(env: Env) =>\n"
        "C.f(); G.g[U32](1)";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, RepeatLoopWithoutElseInnerLoopJumps)
{
  // A break or continue that targets an inner loop doesn't reach the outer
  // repeat loop's else clause.
  const char* src =
    "actor Main\n"
    "  fun f(c: Bool): U32 =>\n"
    "    repeat\n"
    "      while c do break end\n"
    "      repeat if c then continue end; None until true end\n"
    "      U32(1)\n"
    "    until true end\n"
    "  new create(env: Env) =>\n"
    "    f(true)";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, RepeatLoopWithoutElseLiteralAndStructBody)
{
  const char* src =
    "struct S\n"
    "  var x: U32 = 0\n"
    "actor Main\n"
    "  fun f(): U8 =>\n"
    "    repeat 1 until true end\n"
    "  fun g(): S =>\n"
    "    repeat S until true end\n"
    "  fun h(): U32 =>\n"
    "    repeat break U32(2) until false end\n"
    "  new create(env: Env) =>\n"
    "    f(); g(); h()";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, LifetimeIntrinsicsHaveSinglePointerArgument)
{
  // LLVM 22 dropped the leading size argument from llvm.lifetime.start and
  // llvm.lifetime.end; they now take a single pointer. A two-argument call
  // is rejected by the module verifier, so confirm codegen emits exactly one
  // argument. The union plus match capture below forces scoped locals, which
  // is what makes codegen emit lifetime markers.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: (U64 | None) = U64(1)\n"
    "    match x\n"
    "    | let n: U64 => None\n"
    "    end";

  TEST_COMPILE(src);

  auto module = llvm::unwrap(compile->module);

  size_t lifetime_calls = 0;
  for(auto& function : *module)
  {
    for(auto& block : function)
    {
      for(auto& inst : block)
      {
        auto intrinsic = llvm::dyn_cast<llvm::IntrinsicInst>(&inst);
        if(intrinsic == nullptr)
          continue;

        auto id = intrinsic->getIntrinsicID();
        if((id == llvm::Intrinsic::lifetime_start) ||
          (id == llvm::Intrinsic::lifetime_end))
        {
          lifetime_calls++;
          ASSERT_EQ(intrinsic->arg_size(), 1u);
        }
      }
    }
  }

  // Guard against a vacuous pass: the program above must actually emit
  // lifetime markers, or the per-call assertion never runs.
  ASSERT_GT(lifetime_calls, 0u);
}

namespace
{
  llvm::Function* find_defined_function_with_prefix(llvm::Module& module,
    llvm::StringRef prefix)
  {
    for(auto& fn : module)
    {
      if(fn.isDeclaration())
        continue;

      llvm::StringRef name = fn.getName();
      if(name.starts_with(prefix) && !name.ends_with("__send"))
        return &fn;
    }

    return nullptr;
  }

  const llvm::AllocaInst* find_entry_alloca(const llvm::Function& fn,
    llvm::StringRef name)
  {
    for(const auto& inst : fn.getEntryBlock())
    {
      if(const auto* alloca = llvm::dyn_cast<llvm::AllocaInst>(&inst))
      {
        if(alloca->getName() == name)
          return alloca;
      }
    }

    return nullptr;
  }

  struct AllocaLifetimeAudit
  {
    size_t start_count = 0;
    size_t end_count = 0;
    bool access_while_dead = false;
    bool start_while_alive = false;
    bool end_while_dead = false;
  };

  AllocaLifetimeAudit audit_alloca_lifetime(const llvm::Function& fn,
    const llvm::AllocaInst* alloca)
  {
    AllocaLifetimeAudit audit;

    for(const auto& bb : fn)
    {
      for(const auto& inst : bb)
      {
        const auto* intrinsic = llvm::dyn_cast<llvm::IntrinsicInst>(&inst);
        if((intrinsic == nullptr) || (intrinsic->arg_size() < 1) ||
          (intrinsic->getArgOperand(0) != alloca))
          continue;

        if(intrinsic->getIntrinsicID() == llvm::Intrinsic::lifetime_start)
          audit.start_count++;
        else if(intrinsic->getIntrinsicID() == llvm::Intrinsic::lifetime_end)
          audit.end_count++;
      }
    }

    std::set<std::pair<const llvm::BasicBlock*, bool>> visited;
    std::vector<std::pair<const llvm::BasicBlock*, bool>> worklist;
    worklist.push_back({&fn.getEntryBlock(), false});
    visited.insert({&fn.getEntryBlock(), false});

    while(!worklist.empty())
    {
      auto [bb, alive] = worklist.back();
      worklist.pop_back();

      for(const auto& inst : *bb)
      {
        if(const auto* intrinsic = llvm::dyn_cast<llvm::IntrinsicInst>(&inst))
        {
          if((intrinsic->arg_size() >= 1) &&
            (intrinsic->getArgOperand(0) == alloca))
          {
            if(intrinsic->getIntrinsicID() == llvm::Intrinsic::lifetime_start)
            {
              if(alive)
                audit.start_while_alive = true;
              alive = true;
            }
            else if(intrinsic->getIntrinsicID() ==
              llvm::Intrinsic::lifetime_end)
            {
              if(!alive)
                audit.end_while_dead = true;
              alive = false;
            }
          }
        }
        else if(const auto* load = llvm::dyn_cast<llvm::LoadInst>(&inst))
        {
          if((load->getPointerOperand() == alloca) && !alive)
            audit.access_while_dead = true;
        }
        else if(const auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst))
        {
          if((store->getPointerOperand() == alloca) && !alive)
            audit.access_while_dead = true;
        }
      }

      for(const llvm::BasicBlock* succ : llvm::successors(bb))
      {
        auto key = std::make_pair(succ, alive);
        if(visited.insert(key).second)
          worklist.push_back(key);
      }
    }

    return audit;
  }

  size_t count_intrinsic_in_block(const llvm::BasicBlock& bb,
    const llvm::AllocaInst* alloca, llvm::Intrinsic::ID id)
  {
    size_t count = 0;

    for(const auto& inst : bb)
    {
      const auto* intrinsic = llvm::dyn_cast<llvm::IntrinsicInst>(&inst);
      if((intrinsic != nullptr) && (intrinsic->getIntrinsicID() == id) &&
        (intrinsic->arg_size() >= 1) && (intrinsic->getArgOperand(0) == alloca))
        count++;
    }

    return count;
  }
}

TEST_F(CodegenTest, UnionTupleDestructureLifetimeStartInEveryVariant)
{
  // From issue #6944.
  const char* src =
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
    "    lb";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Main_tag_create");
  ASSERT_NE(fn, nullptr);

  const auto* la = find_entry_alloca(*fn, "la");
  const auto* lb = find_entry_alloca(*fn, "lb");
  ASSERT_NE(la, nullptr);
  ASSERT_NE(lb, nullptr);

  size_t variant_blocks = 0;
  for(const auto& bb : *fn)
  {
    if(!bb.getName().starts_with("destructure_variant"))
      continue;

    variant_blocks++;
    EXPECT_EQ(count_intrinsic_in_block(bb, la,
      llvm::Intrinsic::lifetime_start), 1u);
    EXPECT_EQ(count_intrinsic_in_block(bb, lb,
      llvm::Intrinsic::lifetime_start), 1u);
  }
  ASSERT_EQ(variant_blocks, 3u);

  auto la_audit = audit_alloca_lifetime(*fn, la);
  EXPECT_EQ(la_audit.start_count, 3u);
  EXPECT_EQ(la_audit.end_count, 1u);
  EXPECT_FALSE(la_audit.access_while_dead);
  EXPECT_FALSE(la_audit.start_while_alive);
  EXPECT_FALSE(la_audit.end_while_dead);

  auto lb_audit = audit_alloca_lifetime(*fn, lb);
  EXPECT_EQ(lb_audit.start_count, 3u);
  EXPECT_EQ(lb_audit.end_count, 1u);
  EXPECT_FALSE(lb_audit.access_while_dead);
  EXPECT_FALSE(lb_audit.start_while_alive);
  EXPECT_FALSE(lb_audit.end_while_dead);
}

TEST_F(CodegenTest, UnionTupleDestructurePreviouslyConsumedVarLifetimeStart)
{
  const char* src =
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
    "    b";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Main_tag_create");
  ASSERT_NE(fn, nullptr);

  const auto* a = find_entry_alloca(*fn, "a");
  const auto* live = find_entry_alloca(*fn, "live");
  const auto* b = find_entry_alloca(*fn, "b");
  ASSERT_NE(a, nullptr);
  ASSERT_NE(live, nullptr);
  ASSERT_NE(b, nullptr);

  size_t variant_blocks = 0;
  for(const auto& bb : *fn)
  {
    if(!bb.getName().starts_with("destructure_variant"))
      continue;

    variant_blocks++;
    EXPECT_EQ(count_intrinsic_in_block(bb, a,
      llvm::Intrinsic::lifetime_start), 1u);
    EXPECT_EQ(count_intrinsic_in_block(bb, live,
      llvm::Intrinsic::lifetime_start), 0u);
    EXPECT_EQ(count_intrinsic_in_block(bb, b,
      llvm::Intrinsic::lifetime_start), 1u);
  }
  ASSERT_EQ(variant_blocks, 2u);

  auto a_audit = audit_alloca_lifetime(*fn, a);
  EXPECT_EQ(a_audit.start_count, 3u);
  EXPECT_EQ(a_audit.end_count, 2u);
  EXPECT_FALSE(a_audit.access_while_dead);
  EXPECT_FALSE(a_audit.start_while_alive);
  EXPECT_FALSE(a_audit.end_while_dead);

  auto live_audit = audit_alloca_lifetime(*fn, live);
  EXPECT_EQ(live_audit.start_count, 1u);
  EXPECT_EQ(live_audit.end_count, 1u);
  EXPECT_FALSE(live_audit.access_while_dead);
  EXPECT_FALSE(live_audit.start_while_alive);
  EXPECT_FALSE(live_audit.end_while_dead);

  auto b_audit = audit_alloca_lifetime(*fn, b);
  EXPECT_EQ(b_audit.start_count, 2u);
  EXPECT_EQ(b_audit.end_count, 1u);
  EXPECT_FALSE(b_audit.access_while_dead);
  EXPECT_FALSE(b_audit.start_while_alive);
  EXPECT_FALSE(b_audit.end_while_dead);
}

TEST_F(CodegenTest,
  UnionTupleDestructureRepeatedTargetAndReceiverConsumeLifetime)
{
  // A second lifetime.start for a in one variant invalidates the first store.
  const char* src =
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
    "    recv_consume(flag)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);

  auto* repeated_fn = find_defined_function_with_prefix(*module,
    "Main_ref_repeated");
  ASSERT_NE(repeated_fn, nullptr);
  const auto* a = find_entry_alloca(*repeated_fn, "a");
  ASSERT_NE(a, nullptr);

  size_t repeated_variants = 0;
  for(const auto& bb : *repeated_fn)
  {
    if(!bb.getName().starts_with("destructure_variant"))
      continue;

    repeated_variants++;
    EXPECT_EQ(count_intrinsic_in_block(bb, a,
      llvm::Intrinsic::lifetime_start), 1u);
  }
  ASSERT_EQ(repeated_variants, 2u);

  auto a_audit = audit_alloca_lifetime(*repeated_fn, a);
  EXPECT_EQ(a_audit.start_count, 3u);
  EXPECT_EQ(a_audit.end_count, 2u);
  EXPECT_FALSE(a_audit.access_while_dead);
  EXPECT_FALSE(a_audit.start_while_alive);
  EXPECT_FALSE(a_audit.end_while_dead);

  auto* recv_fn = find_defined_function_with_prefix(*module,
    "Main_ref_recv_consume");
  ASSERT_NE(recv_fn, nullptr);
  const auto* y = find_entry_alloca(*recv_fn, "y");
  const auto* la = find_entry_alloca(*recv_fn, "la");
  ASSERT_NE(y, nullptr);
  ASSERT_NE(la, nullptr);

  size_t recv_variants = 0;
  for(const auto& bb : *recv_fn)
  {
    if(!bb.getName().starts_with("destructure_variant"))
      continue;

    recv_variants++;
    EXPECT_EQ(count_intrinsic_in_block(bb, y,
      llvm::Intrinsic::lifetime_end), 1u);
    EXPECT_EQ(count_intrinsic_in_block(bb, la,
      llvm::Intrinsic::lifetime_start), 1u);
  }
  ASSERT_EQ(recv_variants, 2u);

  auto y_audit = audit_alloca_lifetime(*recv_fn, y);
  EXPECT_EQ(y_audit.start_count, 1u);
  EXPECT_EQ(y_audit.end_count, 2u);
  EXPECT_FALSE(y_audit.access_while_dead);
  EXPECT_FALSE(y_audit.start_while_alive);
  EXPECT_FALSE(y_audit.end_while_dead);

  auto la_audit = audit_alloca_lifetime(*recv_fn, la);
  EXPECT_EQ(la_audit.start_count, 2u);
  EXPECT_EQ(la_audit.end_count, 1u);
  EXPECT_FALSE(la_audit.access_while_dead);
  EXPECT_FALSE(la_audit.start_while_alive);
  EXPECT_FALSE(la_audit.end_while_dead);
}

TEST_F(CodegenTest, UnionTupleDestructureNestedLifetimeStart)
{
  const char* src =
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
    "    lc";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Main_tag_create");
  ASSERT_NE(fn, nullptr);

  const auto* la = find_entry_alloca(*fn, "la");
  const auto* lb = find_entry_alloca(*fn, "lb");
  const auto* lc = find_entry_alloca(*fn, "lc");
  ASSERT_NE(la, nullptr);
  ASSERT_NE(lb, nullptr);
  ASSERT_NE(lc, nullptr);

  auto la_audit = audit_alloca_lifetime(*fn, la);
  EXPECT_EQ(la_audit.start_count, 2u);
  EXPECT_EQ(la_audit.end_count, 1u);
  EXPECT_FALSE(la_audit.access_while_dead);
  EXPECT_FALSE(la_audit.start_while_alive);
  EXPECT_FALSE(la_audit.end_while_dead);

  auto lb_audit = audit_alloca_lifetime(*fn, lb);
  EXPECT_EQ(lb_audit.start_count, 4u);
  EXPECT_EQ(lb_audit.end_count, 1u);
  EXPECT_FALSE(lb_audit.access_while_dead);
  EXPECT_FALSE(lb_audit.start_while_alive);
  EXPECT_FALSE(lb_audit.end_while_dead);

  auto lc_audit = audit_alloca_lifetime(*fn, lc);
  EXPECT_EQ(lc_audit.start_count, 4u);
  EXPECT_EQ(lc_audit.end_count, 1u);
  EXPECT_FALSE(lc_audit.access_while_dead);
  EXPECT_FALSE(lc_audit.start_while_alive);
  EXPECT_FALSE(lc_audit.end_while_dead);
}

TEST_F(CodegenTest, UnionTupleDestructureNestedScopeOuterLocalsLifetime)
{
  const char* src =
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
    "    run(flag)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Main_ref_run");
  ASSERT_NE(fn, nullptr);

  const auto* outer_consumed = find_entry_alloca(*fn, "outer_consumed");
  const auto* outer_live = find_entry_alloca(*fn, "outer_live");
  const auto* outer_untouched = find_entry_alloca(*fn, "outer_untouched");
  const auto* outer_tok = find_entry_alloca(*fn, "outer_tok");
  ASSERT_NE(outer_consumed, nullptr);
  ASSERT_NE(outer_live, nullptr);
  ASSERT_NE(outer_untouched, nullptr);
  ASSERT_NE(outer_tok, nullptr);

  size_t variant_blocks = 0;
  for(const auto& bb : *fn)
  {
    if(!bb.getName().starts_with("destructure_variant"))
      continue;

    variant_blocks++;
    EXPECT_EQ(count_intrinsic_in_block(bb, outer_consumed,
      llvm::Intrinsic::lifetime_start), 1u);
    EXPECT_EQ(count_intrinsic_in_block(bb, outer_live,
      llvm::Intrinsic::lifetime_start), 0u);
    EXPECT_EQ(count_intrinsic_in_block(bb, outer_tok,
      llvm::Intrinsic::lifetime_end), 1u);
  }
  ASSERT_EQ(variant_blocks, 2u);

  auto consumed_audit = audit_alloca_lifetime(*fn, outer_consumed);
  EXPECT_EQ(consumed_audit.start_count, 3u);
  EXPECT_EQ(consumed_audit.end_count, 2u);
  EXPECT_FALSE(consumed_audit.access_while_dead);
  EXPECT_FALSE(consumed_audit.start_while_alive);
  EXPECT_FALSE(consumed_audit.end_while_dead);

  auto live_audit = audit_alloca_lifetime(*fn, outer_live);
  EXPECT_EQ(live_audit.start_count, 1u);
  EXPECT_EQ(live_audit.end_count, 1u);
  EXPECT_FALSE(live_audit.access_while_dead);
  EXPECT_FALSE(live_audit.start_while_alive);
  EXPECT_FALSE(live_audit.end_while_dead);

  auto untouched_audit = audit_alloca_lifetime(*fn, outer_untouched);
  EXPECT_EQ(untouched_audit.start_count, 1u);
  EXPECT_EQ(untouched_audit.end_count, 1u);
  EXPECT_FALSE(untouched_audit.access_while_dead);
  EXPECT_FALSE(untouched_audit.start_while_alive);
  EXPECT_FALSE(untouched_audit.end_while_dead);

  auto tok_audit = audit_alloca_lifetime(*fn, outer_tok);
  EXPECT_EQ(tok_audit.start_count, 1u);
  EXPECT_EQ(tok_audit.end_count, 2u);
  EXPECT_FALSE(tok_audit.access_while_dead);
  EXPECT_FALSE(tok_audit.start_while_alive);
  EXPECT_FALSE(tok_audit.end_while_dead);
}

TEST_F(CodegenTest, DynamicTupleMatchCaptureLifetimeStartInBothBranches)
{
  // Dynamic tuple matching emits boxed and inline paths per element.
  const char* src =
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
    "    nested(if flag then ((U32(1), U32(2)), U32(3)) else None end)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);

  auto* flat_fn = find_defined_function_with_prefix(*module, "Main_box_flat");
  ASSERT_NE(flat_fn, nullptr);
  const auto* a = find_entry_alloca(*flat_fn, "a");
  const auto* b = find_entry_alloca(*flat_fn, "b");
  ASSERT_NE(a, nullptr);
  ASSERT_NE(b, nullptr);

  auto a_audit = audit_alloca_lifetime(*flat_fn, a);
  EXPECT_EQ(a_audit.start_count, 2u);
  EXPECT_EQ(a_audit.end_count, 1u);
  EXPECT_FALSE(a_audit.access_while_dead);
  EXPECT_FALSE(a_audit.start_while_alive);
  EXPECT_FALSE(a_audit.end_while_dead);

  auto b_audit = audit_alloca_lifetime(*flat_fn, b);
  EXPECT_EQ(b_audit.start_count, 2u);
  EXPECT_EQ(b_audit.end_count, 1u);
  EXPECT_FALSE(b_audit.access_while_dead);
  EXPECT_FALSE(b_audit.start_while_alive);
  EXPECT_FALSE(b_audit.end_while_dead);

  auto* nested_fn = find_defined_function_with_prefix(*module,
    "Main_box_nested");
  ASSERT_NE(nested_fn, nullptr);
  const auto* na = find_entry_alloca(*nested_fn, "na");
  const auto* nb = find_entry_alloca(*nested_fn, "nb");
  const auto* nc = find_entry_alloca(*nested_fn, "nc");
  ASSERT_NE(na, nullptr);
  ASSERT_NE(nb, nullptr);
  ASSERT_NE(nc, nullptr);

  auto na_audit = audit_alloca_lifetime(*nested_fn, na);
  EXPECT_EQ(na_audit.start_count, 4u);
  EXPECT_EQ(na_audit.end_count, 1u);
  EXPECT_FALSE(na_audit.access_while_dead);
  EXPECT_FALSE(na_audit.start_while_alive);
  EXPECT_FALSE(na_audit.end_while_dead);

  auto nb_audit = audit_alloca_lifetime(*nested_fn, nb);
  EXPECT_EQ(nb_audit.start_count, 4u);
  EXPECT_EQ(nb_audit.end_count, 1u);
  EXPECT_FALSE(nb_audit.access_while_dead);
  EXPECT_FALSE(nb_audit.start_while_alive);
  EXPECT_FALSE(nb_audit.end_while_dead);

  auto nc_audit = audit_alloca_lifetime(*nested_fn, nc);
  EXPECT_EQ(nc_audit.start_count, 2u);
  EXPECT_EQ(nc_audit.end_count, 1u);
  EXPECT_FALSE(nc_audit.access_while_dead);
  EXPECT_FALSE(nc_audit.start_while_alive);
  EXPECT_FALSE(nc_audit.end_while_dead);
}

TEST_F(CodegenTest, ReemitUninitializedVarDecl)
{
  // From issue #6974.
  const char* src =
    "class Holder\n"
    "  var v: U32 = 0\n"
    "class val Tag\n"
    "  let n: U32\n"
    "  new val create(n': U32) => n = n'\n"
    "  fun eq(that: box->Tag): Bool => n == that.n\n"
    "actor Main\n"
    "  fun mk(b: Bool): ((U32, U32) | (U32, I32)) =>\n"
    "    if b then (U32(1), U32(2)) else (U32(3), I32(4)) end\n"
    "  new create(env: Env) =>\n"
    "    var flag = true\n"
    "    while var w: U32; w = 1; false do None end\n"
    "    while flag and (var wa: U32; wa = 1; false) do None end\n"
    "    let h: Holder ref = Holder\n"
    "    var y: (U32 | I32) = U32(0)\n"
    "    ((var r: Holder; r = h; r).v, y) = mk(flag)\n"
    "    let tn: ((U32, U32) | (I32, U32) | None) = (U32(1), U32(2))\n"
    "    match tn\n"
    "    | (U32((var mn: U32; mn = 1; mn)), U32(2)) => None\n"
    "    end\n"
    "    let tc: ((Tag, U32) | (I32, U32) | None) = (Tag(1), U32(2))\n"
    "    match tc\n"
    "    | (Tag((var mc: U32; mc = 1; mc)), U32(2)) => None\n"
    "    end";

  TEST_COMPILE(src);
}

// codegen_pass_init marks an explicitly provided triple as user_triple so libc
// detection treats it as authoritative (see target_libc_is_musl); a defaulted
// triple leaves it clear.
extern const char* test_argv0;  // the gtest main's argv[0], defined in util.cc

TEST(CodegenPassInitTest, ExplicitTripleSetsUserTriple)
{
  pass_opt_t opt;
  pass_opt_init(&opt);
  opt.argv0 = test_argv0;
  opt.triple = const_cast<char*>("x86_64-unknown-linux-gnu");
  ASSERT_TRUE(codegen_pass_init(&opt));
  EXPECT_TRUE(opt.user_triple);
  codegen_pass_cleanup(&opt);
  pass_opt_done(&opt);
}

TEST(CodegenPassInitTest, DefaultTripleLeavesUserTripleClear)
{
  pass_opt_t opt;
  pass_opt_init(&opt);
  opt.argv0 = test_argv0;
  ASSERT_TRUE(codegen_pass_init(&opt));
  EXPECT_FALSE(opt.user_triple);
  codegen_pass_cleanup(&opt);
  pass_opt_done(&opt);
}

TEST(CodegenPassInitTest, I686TripleGetsSse2)
{
  pass_opt_t opt;
  pass_opt_init(&opt);
  opt.argv0 = test_argv0;
  opt.triple = const_cast<char*>("i686-unknown-linux-gnu");
  ASSERT_TRUE(codegen_pass_init(&opt));
  EXPECT_STREQ(opt.features, "+sse2");
  codegen_pass_cleanup(&opt);
  pass_opt_done(&opt);
}

TEST(CodegenPassInitTest, I686ExistingFeaturesGetsSse2Appended)
{
  pass_opt_t opt;
  pass_opt_init(&opt);
  opt.argv0 = test_argv0;
  opt.triple = const_cast<char*>("i686-unknown-linux-gnu");
  opt.features = const_cast<char*>("+mmx");
  ASSERT_TRUE(codegen_pass_init(&opt));
  EXPECT_STREQ(opt.features, "+mmx,+sse2");
  codegen_pass_cleanup(&opt);
  pass_opt_done(&opt);
}

TEST(CodegenPassInitTest, I686Sse2OverridesExplicitRemoval)
{
  pass_opt_t opt;
  pass_opt_init(&opt);
  opt.argv0 = test_argv0;
  opt.triple = const_cast<char*>("i686-unknown-linux-gnu");
  opt.features = const_cast<char*>("-sse2");
  ASSERT_TRUE(codegen_pass_init(&opt));
  // +sse2 must come after -sse2 so LLVM's last-occurrence-wins gives SSE2.
  EXPECT_STREQ(opt.features, "-sse2,+sse2");
  codegen_pass_cleanup(&opt);
  pass_opt_done(&opt);
}

static void check_x86_64_required_features(const pass_opt_t& opt)
{
  llvm::Triple triple(opt.triple);
  std::string error;
  const llvm::Target* target = llvm::TargetRegistry::lookupTarget(triple,
    error);
  ASSERT_NE(target, nullptr) << error;
  std::unique_ptr<llvm::MCSubtargetInfo> sti(
    target->createMCSubtargetInfo(triple, opt.cpu, opt.features));
  ASSERT_NE(sti, nullptr) << "no MCSubtargetInfo for " << opt.triple;
  EXPECT_TRUE(sti->checkFeatures("+sse")) << opt.features;
  EXPECT_TRUE(sti->checkFeatures("+sse2")) << opt.features;
  EXPECT_TRUE(sti->checkFeatures("+64bit")) << opt.features;
  EXPECT_TRUE(sti->checkFeatures("+64bit-mode")) << opt.features;
}

TEST(CodegenPassInitTest, X86_64RequiredFeaturesOverrideUserRemoval)
{
  const char* triples[] = {
    "x86_64-unknown-linux-gnu",
    "x86_64-apple-macosx",
    "x86_64-pc-windows-msvc",
    "x86_64-unknown-linux-gnux32",
  };
  const char* cpus[] = { NULL, "x86-64" };
  const char* features[] = {
    NULL,
    "",
    "+sse4.2,-avx2,+avx",
    "-sse",
    "-sse2",
    "-64bit",
    "-64bit-mode",
    "-sse,-sse2,-64bit,-64bit-mode",
    "+sse2,-sse2,+64bit,-64bit,+64bit-mode,-64bit-mode",
  };

  for(const char* t : triples)
  {
    for(const char* c : cpus)
    {
      for(const char* f : features)
      {
        SCOPED_TRACE(std::string("triple=") + t + " cpu="
          + (c == NULL ? "(none)" : c) + " features="
          + (f == NULL ? "(none)" : f));
        pass_opt_t opt;
        pass_opt_init(&opt);
        opt.argv0 = test_argv0;
        opt.triple = const_cast<char*>(t);
        opt.cpu = const_cast<char*>(c);
        opt.features = const_cast<char*>(f);
        ASSERT_TRUE(codegen_pass_init(&opt));

        if(f != NULL)
          EXPECT_EQ(strncmp(opt.features, f, strlen(f)), 0)
            << "user features not kept: " << opt.features;

        check_x86_64_required_features(opt);

        codegen_pass_cleanup(&opt);
        pass_opt_done(&opt);
      }
    }
  }
}

// cx16 is an ordinary x86-64 feature: the CPU decides it unless --features
// turns it on or off. The baseline x86-64 CPU lacks it; x86-64-v2 has it.
TEST(CodegenPassInitTest, X86_64Cx16FollowsCpuAndFeatures)
{
  struct cx16_case_t
  {
    const char* cpu;
    const char* features;
    bool expected;
  };

  const cx16_case_t cases[] = {
    { "x86-64", NULL, false },
    { "x86-64", "", false },
    { "x86-64", "-cx16", false },
    { "x86-64", "+cx16", true },
    { "x86-64", "+cx16,-cx16", false },
    { "x86-64", "-cx16,+cx16", true },
    { "x86-64-v2", NULL, true },
    { "x86-64-v2", "", true },
    { "x86-64-v2", "-cx16", false },
    { "x86-64-v2", "+cx16,-cx16", false },
    { "x86-64-v2", "-cx16,+cx16", true },
  };

  const char* triples[] = {
    "x86_64-unknown-linux-gnu",
    "x86_64-apple-macosx",
    "x86_64-pc-windows-msvc",
    "x86_64-unknown-linux-gnux32",
  };

  for(const char* t : triples)
  {
    for(const cx16_case_t& c : cases)
    {
      SCOPED_TRACE(std::string("triple=") + t + " cpu=" + c.cpu
        + " features=" + (c.features == NULL ? "(none)" : c.features));
      pass_opt_t opt;
      pass_opt_init(&opt);
      opt.argv0 = test_argv0;
      opt.triple = const_cast<char*>(t);
      opt.cpu = const_cast<char*>(c.cpu);
      opt.features = const_cast<char*>(c.features);
      ASSERT_TRUE(codegen_pass_init(&opt));

      // ponyc adds no cx16 entry of its own.
      if((c.features == NULL) || (strstr(c.features, "cx16") == NULL))
        EXPECT_EQ(strstr(opt.features, "cx16"), nullptr) << opt.features;

      llvm::Triple triple(opt.triple);
      std::string error;
      const llvm::Target* target = llvm::TargetRegistry::lookupTarget(
        triple, error);
      ASSERT_NE(target, nullptr) << error;
      std::unique_ptr<llvm::MCSubtargetInfo> sti(
        target->createMCSubtargetInfo(triple, opt.cpu, opt.features));
      ASSERT_NE(sti, nullptr);
      EXPECT_EQ(sti->checkFeatures("+cx16"), c.expected) << opt.features;

      codegen_pass_cleanup(&opt);
      pass_opt_done(&opt);
    }
  }
}

#if defined(__x86_64__) || defined(_M_X64)
// A native build with no --triple or --cpu takes the host's triple and CPU, a
// different path from the explicit-triple builds above.
TEST(CodegenPassInitTest, X86_64HostRequiredFeaturesOverrideUserRemoval)
{
  pass_opt_t opt;
  pass_opt_init(&opt);
  opt.argv0 = test_argv0;
  opt.features = const_cast<char*>(
    "-sse,-sse2,-64bit,-64bit-mode,-cx16");
  ASSERT_TRUE(codegen_pass_init(&opt));
  check_x86_64_required_features(opt);

  // A feature the user turns off stays off, whatever the host CPU has.
  llvm::Triple triple(opt.triple);
  std::string error;
  const llvm::Target* target = llvm::TargetRegistry::lookupTarget(triple,
    error);
  ASSERT_NE(target, nullptr) << error;
  std::unique_ptr<llvm::MCSubtargetInfo> sti(
    target->createMCSubtargetInfo(triple, opt.cpu, opt.features));
  ASSERT_NE(sti, nullptr);
  EXPECT_FALSE(sti->checkFeatures("+cx16")) << opt.features;

  codegen_pass_cleanup(&opt);
  pass_opt_done(&opt);
}
#endif

TEST(CodegenPassInitTest, NonX86_64TriplesGetNo64BitRequirements)
{
  const char* triples[] = {
    "i686-unknown-linux-gnu",
    "aarch64-unknown-linux-gnu",
  };

  for(const char* t : triples)
  {
    SCOPED_TRACE(std::string("triple=") + t);
    pass_opt_t opt;
    pass_opt_init(&opt);
    opt.argv0 = test_argv0;
    opt.triple = const_cast<char*>(t);
    ASSERT_TRUE(codegen_pass_init(&opt));
    EXPECT_EQ(strstr(opt.features, "64bit"), nullptr)
      << "features: " << opt.features;
    if(!target_is_x86(opt.triple))
      EXPECT_STREQ(opt.features, "");
    codegen_pass_cleanup(&opt);
    pass_opt_done(&opt);
  }
}

TEST(CodegenPassInitTest, X86_64OptionalFeaturesRemainConfigurable)
{
  const char* features[] = { "+avx2,-avx2", "-avx2,+avx2" };

  for(size_t i = 0; i < 2; i++)
  {
    SCOPED_TRACE(features[i]);
    std::string input = std::string(
      "-sse,-sse2,-64bit,-64bit-mode,") + features[i];
    pass_opt_t opt;
    pass_opt_init(&opt);
    opt.argv0 = test_argv0;
    opt.triple = const_cast<char*>("x86_64-unknown-linux-gnu");
    opt.cpu = const_cast<char*>("x86-64");
    opt.features = const_cast<char*>(input.c_str());
    ASSERT_TRUE(codegen_pass_init(&opt));
    check_x86_64_required_features(opt);

    llvm::Triple triple(opt.triple);
    std::string error;
    const llvm::Target* target = llvm::TargetRegistry::lookupTarget(triple,
      error);
    ASSERT_NE(target, nullptr) << error;
    std::unique_ptr<llvm::MCSubtargetInfo> sti(
      target->createMCSubtargetInfo(triple, opt.cpu, opt.features));
    ASSERT_NE(sti, nullptr);
    EXPECT_EQ(sti->checkFeatures("+avx2"), i == 1) << opt.features;

    codegen_pass_cleanup(&opt);
    pass_opt_done(&opt);
  }
}

TEST(CodegenPassInitTest, CShimPreservesRequiredFeatureOrder)
{
  pass_opt_t opt;
  pass_opt_init(&opt);
  opt.argv0 = test_argv0;
  opt.triple = const_cast<char*>("x86_64-unknown-linux-gnu");
  opt.features = const_cast<char*>(
    "-sse,-sse2,-64bit,-64bit-mode");
  ASSERT_TRUE(codegen_pass_init(&opt));
  check_x86_64_required_features(opt);

  std::vector<const char*> args;
  cshim_target_args(&opt, args);
  std::string features;
  for(size_t i = 0; i < args.size(); i++)
  {
    if(strcmp(args[i], "-target-feature") == 0)
    {
      ASSERT_LT(i + 1, args.size());
      if(!features.empty())
        features += ',';
      features += args[++i];
    }
  }
  EXPECT_EQ(features, opt.features);

  codegen_pass_cleanup(&opt);
  pass_opt_done(&opt);
}

struct pass_init_result_t
{
  bool accepted;
  std::vector<std::string> errors;
  std::string llvm_output;
};

// Runs codegen_pass_init with the given --triple, --cpu and --features values
// (NULL for an option not given). llvm_output is what was written to stderr
// during the call; ponyc's own errors are collected, not printed, so any
// output there comes from LLVM.
static pass_init_result_t pass_init_with(const char* triple, const char* cpu,
  const char* features)
{
  pass_init_result_t result;
  pass_opt_t opt;
  pass_opt_init(&opt);
  opt.argv0 = test_argv0;
  opt.triple = const_cast<char*>(triple);
  opt.cpu = const_cast<char*>(cpu);
  opt.features = const_cast<char*>(features);
  testing::internal::CaptureStderr();
  result.accepted = codegen_pass_init(&opt);
  result.llvm_output = testing::internal::GetCapturedStderr();
  for(errormsg_t* e = errors_get_first(opt.check.errors); e != NULL;
    e = e->next)
    result.errors.push_back(e->msg);
  codegen_pass_cleanup(&opt);
  pass_opt_done(&opt);
  return result;
}

TEST(CodegenPassInitTest, FeaturesWithEmptyEntryRejected)
{
  const char* features[] = {
    "+sse4.2,",
    ",+sse4.2",
    "+sse4.2,,+avx",
    ",",
  };

  for(const char* f : features)
  {
    SCOPED_TRACE(std::string("features=") + f);
    pass_init_result_t r =
      pass_init_with("x86_64-unknown-linux-gnu", NULL, f);
    EXPECT_FALSE(r.accepted);
    std::vector<std::string> expected = {
      std::string("invalid --features value \"") + f
        + "\": empty feature entry"
    };
    EXPECT_EQ(r.errors, expected);
  }
}

TEST(CodegenPassInitTest, FeaturesWithoutSignRejected)
{
  const char* cases[][2] = {
    { "cx16", "cx16" },
    { "+sse4.2, +avx", " +avx" },
    { "+sse4.2,avx", "avx" },
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(std::string("features=") + c[0]);
    pass_init_result_t r =
      pass_init_with("x86_64-unknown-linux-gnu", NULL, c[0]);
    EXPECT_FALSE(r.accepted);
    std::vector<std::string> expected = {
      std::string("invalid --features value \"") + c[0] + "\": feature \""
        + c[1] + "\" must start with '+' or '-'"
    };
    EXPECT_EQ(r.errors, expected);
  }
}

TEST(CodegenPassInitTest, WellFormedFeaturesAccepted)
{
  // LLVM ignores an unknown feature name with a warning, so only the format
  // is checked.
  const char* features[] = {
    "",
    "+sse4.2",
    "+sse4.2,-avx",
    "+notafeature",
  };

  for(const char* f : features)
  {
    SCOPED_TRACE(std::string("features=") + f);
    pass_init_result_t r =
      pass_init_with("x86_64-unknown-linux-gnu", NULL, f);
    EXPECT_TRUE(r.accepted);
    EXPECT_TRUE(r.errors.empty());
  }
}

TEST(CodegenPassInitTest, InvalidCpuRejected)
{
  const char* cases[][2] = {
    { "x86_64-unknown-linux-gnu", "bogus" },
    { "x86_64-unknown-linux-gnu", "athlon-xp" },
    { "x86_64-unknown-linux-gnu", "generic" },
    { "x86_64-unknown-linux-gnu", "help" },
    { "i686-unknown-linux-gnu", "bogus" },
    { "aarch64-unknown-linux-gnu", "bogus" },
    { "aarch64-unknown-linux-gnu", "help" },
    { "riscv64-unknown-linux-gnu", "bogus" },
    { "riscv64-unknown-linux-gnu", "generic-rv32" },
    { "riscv64-unknown-linux-gnu", "rocket" },
    { "riscv32-unknown-linux-gnu", "generic-rv64" },
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(std::string("triple=") + c[0] + " cpu=" + c[1]);
    pass_init_result_t r = pass_init_with(c[0], c[1], NULL);
    EXPECT_FALSE(r.accepted);
    std::vector<std::string> expected = {
      std::string("invalid --cpu value \"") + c[1]
        + "\": not a recognized processor for target " + c[0]
    };
    EXPECT_EQ(r.errors, expected);
    EXPECT_EQ(r.llvm_output, "");
  }
}

TEST(CodegenPassInitTest, ValidCpuAccepted)
{
  const char* cases[][2] = {
    { "x86_64-unknown-linux-gnu", "" },
    { "x86_64-unknown-linux-gnu", "x86-64" },
    { "x86_64-unknown-linux-gnu", "znver3" },
    { "i686-unknown-linux-gnu", "athlon-xp" },
    { "aarch64-unknown-linux-gnu", "generic" },
    { "arm64-apple-macosx", "apple-m1" },
    { "riscv64-unknown-linux-gnu", "generic-rv64" },
    { "riscv32-unknown-linux-gnu", "generic-rv32" },
  };

  for(auto& c : cases)
  {
    SCOPED_TRACE(std::string("triple=") + c[0] + " cpu=" + c[1]);
    pass_init_result_t r = pass_init_with(c[0], c[1], NULL);
    EXPECT_TRUE(r.accepted);
    EXPECT_TRUE(r.errors.empty());
  }
}

// A triple with no target is reported when the target machine is created.
// Checking the CPU first would report the CPU instead of the triple.
TEST(CodegenPassInitTest, UnknownTripleLeavesCpuUnchecked)
{
  pass_init_result_t r = pass_init_with("bogus-thing", "bogus", NULL);
  EXPECT_TRUE(r.accepted);
  EXPECT_TRUE(r.errors.empty());
}

TEST(CodegenPassInitTest, InvalidFeaturesAndCpuBothReported)
{
  pass_init_result_t r =
    pass_init_with("x86_64-unknown-linux-gnu", "bogus", "cx16");
  EXPECT_FALSE(r.accepted);
  std::vector<std::string> expected = {
    "invalid --features value \"cx16\": feature \"cx16\" must start with "
      "'+' or '-'",
    "invalid --cpu value \"bogus\": not a recognized processor for target "
      "x86_64-unknown-linux-gnu"
  };
  EXPECT_EQ(r.errors, expected);
}


TEST_F(CodegenTest, ShiftLeft128BitOversize)
{
  // Regression test for https://github.com/ponylang/ponyc/issues/6423
  //
  // LLVMConstIntGetZExtValue returned only the low 64 bits of a 128-bit shift
  // amount passed to gen_shl. A shift amount of 0x1_0000_0000_0000_0005
  // (2^64 + 5) truncated to 5, passing the width check.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: U128 = 1 << 0x1_0000_0000_0000_0005\n"
    "    env.out.print(a.string())";

  TEST_ERROR(src);
}


TEST_F(CodegenTest, ShiftRight128BitOversize)
{
  // Regression test for https://github.com/ponylang/ponyc/issues/6423
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: I128 = I128.min_value() >> 0x1_0000_0000_0000_0001\n"
    "    env.out.print(a.string())";

  TEST_ERROR(src);
}


TEST_F(CodegenTest, ShiftLeft128BitExact2to64)
{
  // Regression test for https://github.com/ponylang/ponyc/issues/6423
  //
  // Shift amount of exactly 2^64: the low 64 bits are all zero, so the old
  // truncation produced 0, which passed the width check (0 < 128).
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: U128 = 1 << 0x1_0000_0000_0000_0000\n"
    "    env.out.print(a.string())";

  TEST_ERROR(src);
}


#ifdef PLATFORM_IS_POSIX_BASED

namespace
{
  // Create dir and any missing parents (mkdir -p). Errors (including EEXIST)
  // are ignored: the file operations that follow fail loudly if a dir is
  // missing, so a real failure surfaces there.
  void mkdir_p(const std::string& dir)
  {
    for(size_t i = 1; i <= dir.size(); i++)
    {
      if((i == dir.size()) || (dir[i] == '/'))
        mkdir(dir.substr(0, i).c_str(), 0700);
    }
  }

  int rm_entry(const char* path, const struct stat*, int, struct FTW*)
  {
    remove(path);
    return 0;
  }

  void remove_tree(const std::string& base)
  {
    nftw(base.c_str(), rm_entry, 16, FTW_DEPTH | FTW_PHYS);
  }
}

// An explicit --sysroot with usr/lib and usr/include is the macOS SDK. One that
// lacks either is an error, not a fallback to the local SDK.
TEST_F(CodegenTest, MacosSdkRootChecksSysroot)
{
  std::vector<std::string> roots;
  struct Cleanup
  {
    pass_opt_t* opt;
    std::vector<std::string>* roots;
    ~Cleanup()
    {
      opt->sysroot = NULL;
      for(const std::string& root : *roots)
        remove_tree(root);
    }
  } cleanup{&opt, &roots};

  char sdk_tmpl[] = "/tmp/ponyc_macos_sdk_XXXXXX";
  char no_lib_tmpl[] = "/tmp/ponyc_macos_no_lib_XXXXXX";
  char no_include_tmpl[] = "/tmp/ponyc_macos_no_include_XXXXXX";
  ASSERT_NE(mkdtemp(sdk_tmpl), nullptr);
  ASSERT_NE(mkdtemp(no_lib_tmpl), nullptr);
  ASSERT_NE(mkdtemp(no_include_tmpl), nullptr);
  std::string sdk = sdk_tmpl;
  std::string no_lib = no_lib_tmpl;
  std::string no_include = no_include_tmpl;
  roots.push_back(sdk);
  roots.push_back(no_lib);
  roots.push_back(no_include);

  mkdir_p(sdk + "/usr/lib");
  mkdir_p(sdk + "/usr/include");
  mkdir_p(no_lib + "/usr/include");
  mkdir_p(no_include + "/usr/lib");

  errors_t* errors = opt.check.errors;

  opt.sysroot = const_cast<char*>(sdk.c_str());
  const char* root = macos_sdk_root(&opt, errors);
  ASSERT_NE(root, nullptr);
  EXPECT_EQ(sdk, root);
  EXPECT_EQ(errors_get_count(errors), 0u);

  // A sysroot longer than any path the SDK check can build.
  std::string too_long(PATH_MAX, 'x');

  // The error names the sysroot, except for one too long to fit in it.
  struct Bad { std::string root; const char* expected; bool names_root; };
  Bad bad[] = {
    { no_lib, "is not a macOS SDK: it has no usr/lib directory", true },
    { no_include, "is not a macOS SDK: it has no usr/include directory",
      true },
    { too_long, "sysroot is too long", false },
  };
  for(const Bad& entry : bad)
  {
    SCOPED_TRACE(entry.expected);
    size_t before = errors_get_count(errors);
    opt.sysroot = const_cast<char*>(entry.root.c_str());
    EXPECT_EQ(macos_sdk_root(&opt, errors), nullptr);
    ASSERT_EQ(errors_get_count(errors), before + 1);

    errormsg_t* e = errors_get_first(errors);
    for(size_t i = 0; i < before; i++)
      e = e->next;
    std::string msg = e->msg;
    if(entry.names_root)
      EXPECT_NE(msg.find(entry.root), std::string::npos) << msg;
    EXPECT_NE(msg.find(entry.expected), std::string::npos) << msg;
  }
}

#endif

#ifdef PLATFORM_IS_LINUX

namespace
{
  // Create an empty libc.so.6 under <base><subdir> -- the glibc marker the
  // fingerprint looks for. Its contents are never read, only its presence.
  bool put_libc_so_6(const std::string& base, const char* subdir)
  {
    std::string dir = base + subdir;
    mkdir_p(dir);
    int fd = open((dir + "/libc.so.6").c_str(), O_CREAT | O_WRONLY, 0644);
    if(fd < 0)
      return false;
    close(fd);
    return true;
  }

  // Replace opt->triple, keeping it an LLVM-owned string so TearDown's codegen
  // cleanup frees it exactly once however the test exits.
  void set_triple(pass_opt_t* opt, const char* triple)
  {
    LLVMDisposeMessage(opt->triple);
    opt->triple = LLVMCreateMessage(triple);
  }
}

// An empty --sysroot means no --sysroot, so the SDK comes from xcrun or the
// CommandLineTools SDK. A Linux host has neither, so the result is the
// not-found error, not the host root.
TEST_F(CodegenTest, MacosSdkRootEmptySysrootFindsNoSdkOnLinux)
{
  char empty[] = "";
  opt.sysroot = empty;
  errors_t* errors = opt.check.errors;
  const char* root = macos_sdk_root(&opt, errors);
  opt.sysroot = NULL;

  EXPECT_EQ(root, nullptr);
  ASSERT_EQ(errors_get_count(errors), 1u);
  std::string msg = errors_get_first(errors)->msg;
  EXPECT_NE(msg.find("could not find the macOS SDK"), std::string::npos)
    << msg;
}

// target_libc_is_musl decides the target C library. With no explicit triple it
// fingerprints the sysroot -- glibc ships libc.so.6 in a standard lib
// directory, musl never does. An explicit triple, a musl-named default triple,
// and a non-Linux target each short-circuit that probe.
TEST_F(CodegenTest, TargetLibcMuslDetection)
{
  struct NixEnvironment
  {
    bool had_cc = getenv("NIX_CC") != NULL;
    bool had_ldflags = getenv("NIX_LDFLAGS") != NULL;
    std::string cc = had_cc ? getenv("NIX_CC") : "";
    std::string ldflags = had_ldflags ? getenv("NIX_LDFLAGS") : "";

    ~NixEnvironment()
    {
      if(had_cc)
        setenv("NIX_CC", cc.c_str(), 1);
      else
        unsetenv("NIX_CC");

      if(had_ldflags)
        setenv("NIX_LDFLAGS", ldflags.c_str(), 1);
      else
        unsetenv("NIX_LDFLAGS");
    }
  } environment;
  ASSERT_EQ(unsetenv("NIX_CC"), 0);
  ASSERT_EQ(unsetenv("NIX_LDFLAGS"), 0);

  // Reset opt.sysroot and remove the temp sysroots on every exit path,
  // including a fatal ASSERT_* (which returns from the test body). opt.triple
  // is left LLVM-owned throughout, so TearDown frees it independently.
  std::vector<std::string> roots;
  struct Cleanup
  {
    pass_opt_t* opt;
    std::vector<std::string>* roots;
    ~Cleanup()
    {
      opt->sysroot = NULL;
      for(const std::string& root : *roots)
        remove_tree(root);
    }
  } cleanup{&opt, &roots};

  char glibc_tmpl[] = "/tmp/ponyc_libc_glibc_XXXXXX";
  char musl_tmpl[] = "/tmp/ponyc_libc_musl_XXXXXX";
  char split_tmpl[] = "/tmp/ponyc_libc_split_XXXXXX";
  ASSERT_NE(mkdtemp(glibc_tmpl), nullptr);
  ASSERT_NE(mkdtemp(musl_tmpl), nullptr);
  ASSERT_NE(mkdtemp(split_tmpl), nullptr);
  std::string glibc_root = glibc_tmpl;
  std::string musl_root = musl_tmpl;
  std::string split_root = split_tmpl;
  roots.push_back(glibc_root);
  roots.push_back(musl_root);
  roots.push_back(split_root);

  // usr-merged glibc: libc.so.6 in /usr/lib. musl: none anywhere. Non-usr-
  // merged glibc: libc.so.6 in /lib, where crt1.o would sit in /usr/lib.
  ASSERT_TRUE(put_libc_so_6(glibc_root, "/usr/lib"));
  ASSERT_TRUE(put_libc_so_6(split_root, "/lib"));

  // A gnu, non-musl Linux triple so the fingerprint runs. It tests for
  // libc.so.6 by path with no ELF/arch validation, so a fixed triple keeps the
  // test host-independent. opt.triple stays LLVM-owned (see set_triple).
  set_triple(&opt, "x86_64-unknown-linux-gnu");
  opt.user_triple = false;

  // libc.so.6 present in a standard lib dir -> glibc.
  opt.sysroot = const_cast<char*>(glibc_root.c_str());
  ASSERT_FALSE(target_libc_is_musl(&opt));

  // libc.so.6 absent everywhere -> musl.
  opt.sysroot = const_cast<char*>(musl_root.c_str());
  ASSERT_TRUE(target_libc_is_musl(&opt));

  // Non-usr-merged split (libc.so.6 in /lib, not beside the crt dir) -> glibc.
  opt.sysroot = const_cast<char*>(split_root.c_str());
  ASSERT_FALSE(target_libc_is_musl(&opt));

  // An explicit --triple wins over the fingerprint: musl-looking sysroot, gnu
  // triple -> glibc.
  opt.sysroot = const_cast<char*>(musl_root.c_str());
  opt.user_triple = true;
  ASSERT_FALSE(target_libc_is_musl(&opt));

  // A non-Linux target is never musl, whatever the host filesystem holds.
  opt.user_triple = false;
  set_triple(&opt, "x86_64-unknown-freebsd");
  ASSERT_FALSE(target_libc_is_musl(&opt));

  // A default triple that already names musl is trusted without probing -- the
  // glibc-looking sysroot must not flip it back.
  set_triple(&opt, "x86_64-unknown-linux-musl");
  opt.sysroot = const_cast<char*>(glibc_root.c_str());
  ASSERT_TRUE(target_libc_is_musl(&opt));

  // Debian i386 keeps glibc in /usr/lib/i386-linux-gnu, whichever i*86 the
  // default triple names.
  char i386_tmpl[] = "/tmp/ponyc_libc_i386_XXXXXX";
  ASSERT_NE(mkdtemp(i386_tmpl), nullptr);
  std::string i386_root = i386_tmpl;
  roots.push_back(i386_root);
  ASSERT_TRUE(put_libc_so_6(i386_root, "/usr/lib/i386-linux-gnu"));
  set_triple(&opt, "i686-pc-linux-gnu");
  opt.sysroot = const_cast<char*>(i386_root.c_str());
  ASSERT_FALSE(target_libc_is_musl(&opt));

  std::string nix_libc = glibc_root + "/nix-libc";
  ASSERT_TRUE(put_libc_so_6(nix_libc, "/lib"));
  std::string wrapper = glibc_root + "/wrapper";
  mkdir_p(wrapper + "/nix-support");
  FILE* orig_libc = fopen((wrapper + "/nix-support/orig-libc").c_str(), "w");
  ASSERT_NE(orig_libc, nullptr);
  int written = fprintf(orig_libc, "%s\n", nix_libc.c_str());
  ASSERT_EQ(fclose(orig_libc), 0);
  ASSERT_GT(written, 0);
  ASSERT_EQ(setenv("NIX_CC", wrapper.c_str(), 1), 0);
  set_triple(&opt, "x86_64-unknown-linux-gnu");
  opt.sysroot = const_cast<char*>(musl_root.c_str());
  ASSERT_FALSE(target_libc_is_musl(&opt));
  ASSERT_EQ(unlink((nix_libc + "/lib/libc.so.6").c_str()), 0);
  ASSERT_TRUE(target_libc_is_musl(&opt));
}

namespace
{
  // Restores NIX_CC, NIX_LDFLAGS and NIX_CFLAGS_COMPILE on every exit path,
  // and starts each test with all three unset.
  struct NixVariables
  {
    const char* names[3] = {"NIX_CC", "NIX_LDFLAGS", "NIX_CFLAGS_COMPILE"};
    bool had[3];
    std::string values[3];

    NixVariables()
    {
      for(int i = 0; i < 3; i++)
      {
        const char* value = getenv(names[i]);
        had[i] = value != NULL;
        values[i] = had[i] ? value : "";
        unsetenv(names[i]);
      }
    }

    ~NixVariables()
    {
      for(int i = 0; i < 3; i++)
      {
        if(had[i])
          setenv(names[i], values[i].c_str(), 1);
        else
          unsetenv(names[i]);
      }
    }
  };

  // A Linux triple of an architecture other than the build machine's, so a
  // build for it is a cross build on any host. Its environment is env.
  std::string cross_linux_triple(const char* env)
  {
    char* host = LLVMGetDefaultTargetTriple();
    bool host_is_aarch64 = (strncmp(host, "aarch64", 7) == 0)
      || (strncmp(host, "arm64", 5) == 0);
    LLVMDisposeMessage(host);
    return std::string(host_is_aarch64 ? "x86_64" : "aarch64")
      + "-unknown-linux-" + env;
  }

  // A Nix-store path of the glibc loader for an architecture other than
  // triple's.
  const char* other_arch_glibc_loader(const std::string& triple)
  {
    return (triple.compare(0, 7, "aarch64") == 0)
      ? "/nix/store/x-glibc/lib/ld-linux-x86-64.so.2"
      : "/nix/store/x-glibc/lib/ld-linux-aarch64.so.1";
  }

  // Write <wrapper>/nix-support/dynamic-linker naming loader, or remove it
  // when loader is NULL.
  bool set_nix_loader(const std::string& wrapper, const char* loader)
  {
    std::string file = wrapper + "/nix-support/dynamic-linker";
    unlink(file.c_str());

    if(loader == NULL)
      return true;

    FILE* f = fopen(file.c_str(), "w");
    if(f == NULL)
      return false;

    int written = fprintf(f, "%s\n", loader);
    return (fclose(f) == 0) && (written > 0);
  }
}

// The dynamic linker each target's binaries name in PT_INTERP.
TEST_F(CodegenTest, TargetDynamicLinkerForEachTarget)
{
  struct LoaderCase
  {
    const char* triple;
    bool is_musl;
    const char* loader;
  };

  const LoaderCase cases[] = {
    {"x86_64-unknown-linux-gnu", false, "/lib64/ld-linux-x86-64.so.2"},
    {"x86_64-unknown-linux-musl", true, "/lib/ld-musl-x86_64.so.1"},
    // is_musl, not the triple's environment, picks the C library.
    {"x86_64-unknown-linux-gnu", true, "/lib/ld-musl-x86_64.so.1"},
    {"aarch64-unknown-linux-musl", false, "/lib/ld-linux-aarch64.so.1"},
    {"aarch64-unknown-linux-gnu", false, "/lib/ld-linux-aarch64.so.1"},
    {"aarch64-unknown-linux-musl", true, "/lib/ld-musl-aarch64.so.1"},
    {"i686-unknown-linux-gnu", false, "/lib/ld-linux.so.2"},
    {"i686-unknown-linux-musl", true, "/lib/ld-musl-i386.so.1"},
    {"riscv64-unknown-linux-gnu", false, "/lib/ld-linux-riscv64-lp64d.so.1"},
    {"riscv64-unknown-linux-musl", true, "/lib/ld-musl-riscv64.so.1"},
    {"armv7-unknown-linux-gnueabihf", false, "/lib/ld-linux-armhf.so.3"},
    {"armv7-unknown-linux-musleabihf", true, "/lib/ld-musl-armhf.so.1"},
    {"armv6-unknown-linux-gnueabi", false, "/lib/ld-linux.so.3"},
    {"armv6-unknown-linux-musleabi", true, "/lib/ld-musl-arm.so.1"},
    {"x86_64-unknown-freebsd", false, "/libexec/ld-elf.so.1"},
    {"x86_64-unknown-dragonfly", false, "/libexec/ld-elf.so.2"},
    {"x86_64-unknown-openbsd", false, "/usr/libexec/ld.so"},
    {"arm64-apple-macosx", false, NULL},
    {"x86_64-pc-windows-msvc", false, NULL},
    {"powerpc64le-unknown-linux-gnu", false, NULL},
    {"riscv32-unknown-linux-gnu", false, NULL},
  };

  for(const LoaderCase& c : cases)
  {
    set_triple(&opt, c.triple);
    const char* loader = target_dynamic_linker(&opt, c.is_musl);

    if(c.loader == NULL)
      EXPECT_EQ(loader, nullptr) << c.triple;
    else
      EXPECT_STREQ(loader, c.loader) << c.triple;
  }
}

// system_triple and cross_toolchain_triple differ for 32-bit x86 only: i386
// for the multiarch tuple, the triple's own i*86 for the toolchain.
TEST_F(CodegenTest, MultiarchTupleAndToolchainTripleForEachTarget)
{
  struct TripleCase
  {
    const char* triple;
    const char* multiarch;
    const char* toolchain;
  };

  const TripleCase cases[] = {
    {"i686-pc-linux-gnu", "i386-linux-gnu", "i686-linux-gnu"},
    {"i586-unknown-linux-gnu", "i386-linux-gnu", "i586-linux-gnu"},
    {"i486-unknown-linux-gnu", "i386-linux-gnu", "i486-linux-gnu"},
    {"i386-unknown-linux-gnu", "i386-linux-gnu", "i386-linux-gnu"},
    {"i686-unknown-linux-musl", "i386-linux-musl", "i686-linux-musl"},
    {"x86_64-unknown-linux-gnu", "x86_64-linux-gnu", "x86_64-linux-gnu"},
    {"aarch64-unknown-linux-gnu", "aarch64-linux-gnu", "aarch64-linux-gnu"},
    {"riscv64-unknown-linux-gnu", "riscv64-linux-gnu", "riscv64-linux-gnu"},
    {"armv7l-unknown-linux-gnueabihf", "arm-linux-gnueabihf",
      "arm-linux-gnueabihf"},
    {"armv6-unknown-linux-gnueabi", "arm-linux-gnueabi", "arm-linux-gnueabi"},
    {"thumbv7-unknown-linux-gnueabihf", "arm-linux-gnueabihf",
      "arm-linux-gnueabihf"},
  };

  for(const TripleCase& c : cases)
  {
    set_triple(&opt, c.triple);
    EXPECT_STREQ(system_triple(&opt), c.multiarch) << c.triple;
    EXPECT_STREQ(cross_toolchain_triple(&opt), c.toolchain) << c.triple;
  }
}

// A native build uses the Nix environment as nixenv_probe reads it. A cross
// build uses it only when the Nix toolchain's dynamic linker is the target's.
TEST_F(CodegenTest, NixEnvironmentUsedOnlyForItsTarget)
{
  NixVariables variables;

  char tmpl[] = "/tmp/ponyc_nix_target_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string wrapper = tmpl;
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{wrapper};
  mkdir_p(wrapper + "/nix-support");
  ASSERT_EQ(setenv("NIX_CC", wrapper.c_str(), 1), 0);

  nixenv_t nix;

  // Native build (the host's default triple): the target check doesn't
  // apply.
  char* host = LLVMGetDefaultTargetTriple();
  set_triple(&opt, host);
  LLVMDisposeMessage(host);
  opt.user_triple = false;
  EXPECT_TRUE(nixenv_probe_target(&opt, &nix));

  std::string gnu = cross_linux_triple("gnu");
  std::string musl = cross_linux_triple("musl");
  std::string arch = gnu.substr(0, gnu.find('-'));
  std::string glibc_loader = std::string("/nix/store/y-glibc/lib/")
    + (arch == "aarch64" ? "ld-linux-aarch64.so.1" : "ld-linux-x86-64.so.2");
  std::string musl_loader = std::string("/nix/store/z-musl/lib/ld-musl-")
    + arch + ".so.1";

  // A native build uses whatever loader the Nix toolchain records, even one
  // that doesn't match the default triple's C library: LLVM's default triple
  // names gnu on musl hosts.
  ASSERT_TRUE(set_nix_loader(wrapper,
    "/nix/store/w-musl/lib/ld-musl-native.so.1"));
  EXPECT_TRUE(nixenv_probe_target(&opt, &nix));
  EXPECT_STREQ(nix.dynamic_linker, "/nix/store/w-musl/lib/ld-musl-native.so.1");
  opt.user_triple = true;

  // The Nix toolchain is for another architecture: not used.
  set_triple(&opt, gnu.c_str());
  ASSERT_TRUE(set_nix_loader(wrapper, other_arch_glibc_loader(gnu)));
  EXPECT_FALSE(nixenv_probe_target(&opt, &nix));
  EXPECT_EQ(nix.dynamic_linker, nullptr);

  // The Nix toolchain targets this architecture and C library: used.
  ASSERT_TRUE(set_nix_loader(wrapper, glibc_loader.c_str()));
  EXPECT_TRUE(nixenv_probe_target(&opt, &nix));

  // No recorded dynamic linker: not used for a cross build.
  ASSERT_TRUE(set_nix_loader(wrapper, NULL));
  EXPECT_FALSE(nixenv_probe_target(&opt, &nix));

  // A musl Nix toolchain is used for a musl target of its architecture...
  set_triple(&opt, musl.c_str());
  ASSERT_TRUE(set_nix_loader(wrapper, musl_loader.c_str()));
  EXPECT_TRUE(nixenv_probe_target(&opt, &nix));

  // ...but not a glibc target of the same architecture.
  set_triple(&opt, gnu.c_str());
  EXPECT_FALSE(nixenv_probe_target(&opt, &nix));
}

// Without --sysroot, a cross build looks for a cross toolchain under /usr,
// and a Nix environment can supply its crt1.o. For a target ponyc knows no
// dynamic linker for, no Nix environment qualifies, and the error says so.
TEST_F(CodegenTest, CrossSysrootIgnoresNixEnvironmentForUnknownLoader)
{
  // ponyc has no ELF machine for powerpc64le, so any crt1.o counts as the
  // target's.
  const char* triple = "powerpc64le-unknown-linux-gnu";
  const char* candidates[] = {
    "/usr/powerpc64le-linux-gnu", "/usr/local/powerpc64le-linux-gnu",
  };
  for(const char* candidate : candidates)
  {
    struct stat st;
    if(stat(candidate, &st) == 0)
      GTEST_SKIP() << candidate << " exists on this host";
  }

  set_triple(&opt, triple);
  opt.user_triple = true;
  if(!is_cross_compiling(&opt))
    GTEST_SKIP() << triple << " is this host's own platform";

  NixVariables variables;

  char tmpl[] = "/tmp/ponyc_nix_sysroot_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string root = tmpl;
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{root};

  std::string wrapper = root + "/wrapper";
  std::string libdir = root + "/lib";
  mkdir_p(wrapper + "/nix-support");
  mkdir_p(libdir);
  ASSERT_TRUE(set_nix_loader(wrapper,
    "/nix/store/x-glibc/lib/ld-linux-x86-64.so.2"));
  int fd = open((libdir + "/crt1.o").c_str(), O_CREAT | O_WRONLY, 0644);
  ASSERT_GE(fd, 0);
  close(fd);
  ASSERT_EQ(setenv("NIX_CC", wrapper.c_str(), 1), 0);
  ASSERT_EQ(setenv("NIX_LDFLAGS", ("-L" + libdir).c_str(), 1), 0);

  errors_t* errors = opt.check.errors;

  EXPECT_EQ(find_cross_toolchain_sysroot(&opt, errors), nullptr);
  ASSERT_EQ(errors_get_count(errors), 1u);
  std::string msg = errors_get_first(errors)->msg;
  EXPECT_NE(msg.find("requires --sysroot"), std::string::npos) << msg;
  EXPECT_NE(msg.find("ponyc doesn't use the Nix environment (NIX_CC)"),
    std::string::npos) << msg;
  EXPECT_NE(msg.find("ponyc knows no dynamic linker for this target"),
    std::string::npos) << msg;

  // A Nix toolchain that records no dynamic linker.
  ASSERT_TRUE(set_nix_loader(wrapper, NULL));
  errors_free(opt.check.errors);
  opt.check.errors = errors_alloc();
  errors = opt.check.errors;
  EXPECT_EQ(find_cross_toolchain_sysroot(&opt, errors), nullptr);
  ASSERT_EQ(errors_get_count(errors), 1u);
  msg = errors_get_first(errors)->msg;
  EXPECT_NE(msg.find("dynamic linker is not recorded"), std::string::npos)
    << msg;

  // Outside a Nix shell the error says nothing about Nix.
  ASSERT_EQ(unsetenv("NIX_CC"), 0);
  errors_free(opt.check.errors);
  opt.check.errors = errors_alloc();
  errors = opt.check.errors;
  EXPECT_EQ(find_cross_toolchain_sysroot(&opt, errors), nullptr);
  ASSERT_EQ(errors_get_count(errors), 1u);
  msg = errors_get_first(errors)->msg;
  EXPECT_EQ(msg.find("Nix environment"), std::string::npos) << msg;
}

// A cross build for 32-bit x86 looks for its toolchain under the triple's own
// i*86, as in Debian's /usr/i686-linux-gnu, not under the multiarch i386.
TEST_F(CodegenTest, CrossSysrootSearchKeepsTheTriplesX86Variant)
{
  NixVariables variables;
  set_triple(&opt, "i686-unknown-linux-gnu");
  opt.user_triple = true;
  errors_t* errors = opt.check.errors;

  const char* sysroot = find_cross_toolchain_sysroot(&opt, errors);

  if(sysroot != NULL)
  {
    // This host has an i686 cross toolchain installed.
    EXPECT_NE(std::string(sysroot).find("/i686-linux-gnu"), std::string::npos)
      << sysroot;
    return;
  }

  ASSERT_EQ(errors_get_count(errors), 1u);
  std::string msg = errors_get_first(errors)->msg;
  EXPECT_NE(msg.find("Searched: /usr/i686-linux-gnu/, "
    "/usr/local/i686-linux-gnu/"), std::string::npos) << msg;
  EXPECT_EQ(msg.find("i386-linux-gnu"), std::string::npos) << msg;
}

// The dynamic linker the ELF link names in PT_INTERP: the Nix toolchain's
// when it builds for the target, the target's otherwise, and a BSD target's
// own loader whatever the Nix environment holds.
TEST_F(CodegenTest, DynamicLinkerPathUsesNixOnlyForItsTarget)
{
  NixVariables variables;

  char tmpl[] = "/tmp/ponyc_nix_loader_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string wrapper = tmpl;
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{wrapper};
  mkdir_p(wrapper + "/nix-support");
  ASSERT_EQ(setenv("NIX_CC", wrapper.c_str(), 1), 0);

  std::string gnu = cross_linux_triple("gnu");
  std::string target_loader = (gnu.compare(0, 7, "aarch64") == 0)
    ? "/lib/ld-linux-aarch64.so.1" : "/lib64/ld-linux-x86-64.so.2";
  std::string nix_target_loader = "/nix/store/y-glibc"
    + target_loader.substr(target_loader.find("/ld-"));
  opt.user_triple = true;

  // Cross build in a Nix shell for another architecture: the target's loader.
  set_triple(&opt, gnu.c_str());
  ASSERT_TRUE(set_nix_loader(wrapper, other_arch_glibc_loader(gnu)));
  EXPECT_STREQ(dynamic_linker_path(&opt), target_loader.c_str());

  // Cross build in a Nix shell for the target: the Nix loader.
  ASSERT_TRUE(set_nix_loader(wrapper, nix_target_loader.c_str()));
  EXPECT_STREQ(dynamic_linker_path(&opt), nix_target_loader.c_str());

  // Cross build for a musl target in a glibc Nix shell: the target's musl
  // loader.
  std::string musl = cross_linux_triple("musl");
  set_triple(&opt, musl.c_str());
  EXPECT_STREQ(dynamic_linker_path(&opt),
    ("/lib/ld-musl-" + musl.substr(0, musl.find('-')) + ".so.1").c_str());

  // A BSD target keeps its own loader, even when a Nix toolchain records one
  // with the same file name.
  set_triple(&opt, "x86_64-unknown-freebsd");
  ASSERT_TRUE(set_nix_loader(wrapper,
    "/nix/store/x-freebsd/libexec/ld-elf.so.1"));
  EXPECT_STREQ(dynamic_linker_path(&opt), "/libexec/ld-elf.so.1");

  // Native build in a Nix shell: the Nix loader.
  char* host = LLVMGetDefaultTargetTriple();
  set_triple(&opt, host);
  LLVMDisposeMessage(host);
  opt.user_triple = false;
  ASSERT_TRUE(set_nix_loader(wrapper, other_arch_glibc_loader(gnu)));
  EXPECT_STREQ(dynamic_linker_path(&opt), other_arch_glibc_loader(gnu));
}

// find_gcc_lib_dir takes the newest GCC built for the target's architecture
// and OS. It skips a GCC built for another OS or for no OS, even a newer one.
TEST_F(CodegenTest, FindGccLibDirTakesOnlyGccForTargetOs)
{
  NixVariables variables;

  char tmpl[] = "/tmp/ponyc_gcc_os_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string root = tmpl;
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{root};

  // <sysroot>/../lib/gcc holds x86-64 GCCs for several OSes. Their versions
  // are higher than any real GCC's, so a GCC on the host never wins.
  std::string sysroot = root + "/sysroot";
  std::string gcc = sysroot + "/../lib/gcc/";
  const char* dirs[] = {
    "x86_64-unknown-freebsd14.1/10000",
    "x86_64-linux-gnu/10001",
    "x86_64-alpine-linux-musl/10002",
    "x86_64-pc-linux-gnu/10003",
    "x86_64-redhat-linux/10004",
    "x86_64-none-elf/10005",
    "x86_64-w64-mingw32/10006",
  };
  mkdir_p(sysroot);
  for(const char* dir : dirs)
  {
    mkdir_p(root + "/lib/gcc/" + dir);
    int fd = open((root + "/lib/gcc/" + dir + "/libgcc.a").c_str(),
      O_CREAT | O_WRONLY, 0644);
    ASSERT_GE(fd, 0);
    close(fd);
  }

  opt.user_triple = true;

  // FreeBSD: only the FreeBSD GCC counts.
  set_triple(&opt, "x86_64-unknown-freebsd");
  const char* found = find_gcc_lib_dir(sysroot.c_str(), "x86_64-", &opt);
  ASSERT_NE(found, nullptr);
  EXPECT_EQ(std::string(found), gcc + dirs[0]);

  // Linux: the newest Linux GCC, whatever the vendor and C library in its
  // name, and not the newer bare-metal or mingw-w64 GCC.
  set_triple(&opt, "x86_64-unknown-linux-gnu");
  found = find_gcc_lib_dir(sysroot.c_str(), "x86_64-", &opt);
  ASSERT_NE(found, nullptr);
  EXPECT_EQ(std::string(found), gcc + dirs[4]);

  // A GCC in the target's root filesystem, <sysroot>/usr/lib/gcc.
  std::string rootfs = root + "/rootfs";
  std::string rootfs_gcc =
    rootfs + "/usr/lib/gcc/x86_64-alpine-linux-musl/10007";
  mkdir_p(rootfs_gcc);
  int fd = open((rootfs_gcc + "/libgcc.a").c_str(), O_CREAT | O_WRONLY, 0644);
  ASSERT_GE(fd, 0);
  close(fd);
  found = find_gcc_lib_dir(rootfs.c_str(), "x86_64-", &opt);
  ASSERT_NE(found, nullptr);
  EXPECT_EQ(std::string(found), rootfs_gcc);

  // A GCC in the target's root filesystem, <sysroot>/usr/lib64/gcc.
  std::string rootfs64 = root + "/rootfs64";
  std::string rootfs64_gcc =
    rootfs64 + "/usr/lib64/gcc/x86_64-suse-linux/10008";
  mkdir_p(rootfs64_gcc);
  fd = open((rootfs64_gcc + "/libgcc.a").c_str(), O_CREAT | O_WRONLY, 0644);
  ASSERT_GE(fd, 0);
  close(fd);
  found = find_gcc_lib_dir(rootfs64.c_str(), "x86_64-", &opt);
  ASSERT_NE(found, nullptr);
  EXPECT_EQ(std::string(found), rootfs64_gcc);
}

// For 32-bit x86, the GCC directory can use another i*86 than the prefix.
TEST_F(CodegenTest, FindGccLibDirMatchesAnyX86VariantFor32BitX86)
{
  NixVariables variables;

  char tmpl[] = "/tmp/ponyc_gcc_x86_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string root = tmpl;
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{root};

  // The versions are higher than any real GCC's, so a GCC on the host never
  // wins. The x86-64 GCC is the newest, and it isn't for the target.
  std::string sysroot = root + "/sysroot";
  std::string gcc = sysroot + "/../lib/gcc/";
  const char* dirs[] = {
    "i386-linux-gnu/10000",
    "i686-linux-gnu/10001",
    "i586-alpine-linux-musl/10002",
    "x86_64-linux-gnu/10003",
  };
  mkdir_p(sysroot);
  for(const char* dir : dirs)
  {
    mkdir_p(root + "/lib/gcc/" + dir);
    int fd = open((root + "/lib/gcc/" + dir + "/libgcc.a").c_str(),
      O_CREAT | O_WRONLY, 0644);
    ASSERT_GE(fd, 0);
    close(fd);
  }

  opt.user_triple = true;
  set_triple(&opt, "i686-pc-linux-gnu");

  for(const char* prefix : {"i386-", "i486-", "i586-", "i686-"})
  {
    const char* found = find_gcc_lib_dir(sysroot.c_str(), prefix, &opt);
    ASSERT_NE(found, nullptr) << prefix;
    EXPECT_EQ(std::string(found), gcc + dirs[2]) << prefix;
  }
}

// The Nix fallback in find_gcc_lib_dir takes a Nix toolchain's libgcc.a only
// when that toolchain builds for the target.
TEST_F(CodegenTest, FindGccLibDirUsesNixOnlyForItsTarget)
{
  NixVariables variables;

  char tmpl[] = "/tmp/ponyc_gcc_nix_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string root = tmpl;
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{root};

  std::string wrapper = root + "/wrapper";
  std::string libdir = root + "/lib";
  std::string sysroot = root + "/sysroot";
  mkdir_p(wrapper + "/nix-support");
  mkdir_p(libdir);
  mkdir_p(sysroot);
  int fd = open((libdir + "/libgcc.a").c_str(), O_CREAT | O_WRONLY, 0644);
  ASSERT_GE(fd, 0);
  close(fd);
  ASSERT_EQ(setenv("NIX_CC", wrapper.c_str(), 1), 0);
  ASSERT_EQ(setenv("NIX_LDFLAGS", ("-L" + libdir).c_str(), 1), 0);

  std::string gnu = cross_linux_triple("gnu");
  std::string arch_prefix = gnu.substr(0, gnu.find('-') + 1);
  std::string nix_target_loader = std::string("/nix/store/y-glibc/lib/")
    + (arch_prefix == "aarch64-"
      ? "ld-linux-aarch64.so.1" : "ld-linux-x86-64.so.2");
  set_triple(&opt, gnu.c_str());
  opt.user_triple = true;

  // A Nix toolchain for another architecture: its libgcc.a doesn't count.
  ASSERT_TRUE(set_nix_loader(wrapper, other_arch_glibc_loader(gnu)));
  const char* found = find_gcc_lib_dir(sysroot.c_str(), arch_prefix.c_str(),
    &opt);
  EXPECT_TRUE((found == NULL) || (libdir != found)) << found;

  // A Nix toolchain for the target: its libgcc.a counts when no installed
  // GCC builds for the target.
  ASSERT_TRUE(set_nix_loader(wrapper, nix_target_loader.c_str()));
  found = find_gcc_lib_dir(sysroot.c_str(), arch_prefix.c_str(), &opt);
  ASSERT_NE(found, nullptr);
  if(libdir != found)
    GTEST_SKIP() << "this host has a GCC for the target: " << found;
}

// For a target with a known dynamic linker, a Nix environment that builds for
// it supplies the cross toolchain's crt1.o, as in a nixpkgs cross shell. One
// that builds for another C library doesn't, and the error names the dynamic
// linker the target needs.
TEST_F(CodegenTest, CrossSysrootUsesNixEnvironmentOnlyForItsTarget)
{
  std::string triple = cross_linux_triple("musl");
  std::string arch = triple.substr(0, triple.find('-'));
  std::string sys = arch + "-linux-musl";
  const std::string candidates[] = {
    "/usr/" + sys, "/usr/local/" + sys,
  };
  for(const std::string& candidate : candidates)
  {
    struct stat st;
    if(stat(candidate.c_str(), &st) == 0)
      GTEST_SKIP() << candidate << " exists on this host";
  }

  NixVariables variables;

  char tmpl[] = "/tmp/ponyc_nix_musl_sysroot_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string root = tmpl;
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{root};

  std::string wrapper = root + "/wrapper";
  std::string libdir = root + "/lib";
  mkdir_p(wrapper + "/nix-support");
  mkdir_p(libdir);

  // An ELF header whose e_machine (offset 18, little-endian) is the target's.
  unsigned char header[20] = {0x7f, 'E', 'L', 'F', 2, 1};
  uint16_t machine = (arch == "aarch64") ? 183 : 62;
  header[18] = (unsigned char)(machine & 0xff);
  header[19] = (unsigned char)(machine >> 8);
  FILE* crt = fopen((libdir + "/crt1.o").c_str(), "wb");
  ASSERT_NE(crt, nullptr);
  size_t written = fwrite(header, 1, sizeof(header), crt);
  ASSERT_EQ(fclose(crt), 0);
  ASSERT_EQ(written, sizeof(header));

  ASSERT_EQ(setenv("NIX_CC", wrapper.c_str(), 1), 0);
  ASSERT_EQ(setenv("NIX_LDFLAGS", ("-L" + libdir).c_str(), 1), 0);
  set_triple(&opt, triple.c_str());
  opt.user_triple = true;
  errors_t* errors = opt.check.errors;

  // A musl toolchain for the target's architecture: its crt1.o counts.
  std::string musl_loader = "/nix/store/z-musl/lib/ld-musl-" + arch + ".so.1";
  ASSERT_TRUE(set_nix_loader(wrapper, musl_loader.c_str()));
  EXPECT_NE(find_cross_toolchain_sysroot(&opt, errors), nullptr);
  EXPECT_EQ(errors_get_count(errors), 0u);

  // A glibc toolchain for the same architecture: not used.
  std::string glibc_loader = std::string("/nix/store/y-glibc/lib/")
    + (arch == "aarch64" ? "ld-linux-aarch64.so.1" : "ld-linux-x86-64.so.2");
  ASSERT_TRUE(set_nix_loader(wrapper, glibc_loader.c_str()));
  EXPECT_EQ(find_cross_toolchain_sysroot(&opt, errors), nullptr);
  ASSERT_EQ(errors_get_count(errors), 1u);
  std::string msg = errors_get_first(errors)->msg;
  EXPECT_NE(msg.find("the Nix toolchain's dynamic linker is " + glibc_loader),
    std::string::npos) << msg;
  EXPECT_NE(msg.find("the target's is /lib/ld-musl-" + arch + ".so.1"),
    std::string::npos) << msg;

  // A musl toolchain for the target with no crt1.o: ponyc uses the Nix
  // environment and finds nothing in it, so the error says nothing about Nix.
  ASSERT_TRUE(set_nix_loader(wrapper, musl_loader.c_str()));
  ASSERT_EQ(unlink((libdir + "/crt1.o").c_str()), 0);
  errors_free(opt.check.errors);
  opt.check.errors = errors_alloc();
  errors = opt.check.errors;
  EXPECT_EQ(find_cross_toolchain_sysroot(&opt, errors), nullptr);
  ASSERT_EQ(errors_get_count(errors), 1u);
  msg = errors_get_first(errors)->msg;
  EXPECT_EQ(msg.find("Nix environment"), std::string::npos) << msg;
}

#endif

// A runtime bitcode triple, a program's target triple, and whether ponyc
// merges that runtime into that program.
struct RuntimeTargetCase
{
  const char* runtime;
  const char* target;
  bool matches;
};

TEST(RuntimeBitcodeTargetTest, MergesOnlyACompatibleRuntime)
{
  const RuntimeTargetCase cases[] =
  {
    // macOS: the same or a newer target version, in either spelling.
    {"arm64-apple-macosx13.0.0", "arm64-apple-macosx13.0.0", true},
    {"arm64-apple-macosx13.0.0", "arm64-apple-macosx14.0.0", true},
    {"arm64-apple-macosx13.0.0", "arm64-apple-darwin22.0.0", true},
    {"aarch64-apple-macosx13.0.0", "arm64-apple-macosx13.0.0", true},
    // A runtime for a newer macOS than the target doesn't match.
    {"arm64-apple-macosx13.0.0", "arm64-apple-macosx12.0.0", false},
    {"arm64-apple-macosx27.0.0", "arm64-apple-macosx13.0.0", false},
    {"arm64-apple-macosx13.0.0", "arm64-apple-darwin21.0.0", false},
    {"arm64-apple-macosx13.1.0", "arm64-apple-macosx13.0.0", false},
    {"arm64-apple-darwin22.0.0", "arm64-apple-macosx13.0.0", true},
    // Versions are only compared when both triples state one.
    {"arm64-apple-macosx13.0.0", "arm64-apple-macosx", true},
    {"arm64-apple-macosx13.0.0", "arm64-apple-darwin", true},
    // ARM and Thumb are one architecture.
    {"thumbv7-unknown-linux-gnueabihf", "armv7-unknown-linux-gnueabihf", true},
    {"thumbebv7-unknown-linux-gnueabihf", "armebv7-unknown-linux-gnueabihf",
      true},
    // The vendor and, outside macOS, the OS version don't matter.
    {"x86_64-unknown-linux-gnu", "x86_64-pc-linux-gnu", true},
    {"x86_64-unknown-freebsd14.0", "x86_64-unknown-freebsd15.0", true},
    // A triple in short form matches its normalized form.
    {"aarch64-unknown-linux-gnu", "aarch64-linux-gnu", true},
    // The environment isn't compared: neither the C library, because LLVM
    // labels a musl host's runtime gnu, nor the ARM float ABI.
    {"x86_64-unknown-linux-gnu", "x86_64-unknown-linux-musl", true},
    {"x86_64-alpine-linux-musl", "x86_64-unknown-linux-musl", true},
    {"armv7-unknown-linux-gnueabi", "armv7-unknown-linux-gnueabihf", true},
    // The architecture and the OS must match.
    {"arm64-apple-macosx13.0.0", "x86_64-apple-macosx13.0.0", false},
    {"arm64-apple-macosx13.0.0", "aarch64-unknown-linux-gnu", false},
    {"aarch64-unknown-linux-gnu", "arm64-apple-macosx13.0.0", false},
    {"arm64-apple-macosx13.0.0", "arm64-apple-ios16.0.0", false},
    {"x86_64-unknown-linux-gnu", "riscv64-unknown-linux-gnu", false},
    {"x86_64-unknown-linux-gnu", "x86_64-unknown-freebsd", false},
    // Bitcode without a triple doesn't match a program's target.
    {"", "x86_64-unknown-linux-gnu", false},
  };

  for(const RuntimeTargetCase& c : cases)
  {
    EXPECT_EQ(c.matches, target_runtime_matches(c.runtime, c.target))
      << c.runtime << " into " << c.target;
  }
}
