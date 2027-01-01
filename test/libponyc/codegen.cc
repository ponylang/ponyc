#include <gtest/gtest.h>
#include <platform.h>

#include <codegen/gencontrol.h>
#include <codegen/gendesc.h>
#include <codegen/gentrace.h>
#include <codegen/gentype.h>
#include "../../src/libponyrt/gc/embedflags.h"

#include "util.h"
#include "trace_holder_util.h"

#include <codegen/genexe.h>
#include <codegen/gencshim.h>
#include <codegen/genopt.h>
#include "../../src/common/lto_metadata.h"
#include <type/subtype.h>
#include <pkg/package.h>
#include <ast/error.h>
#include <../libponyrt/pony.h>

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

#ifdef PLATFORM_IS_LINUX
#include <elf.h>
#include <llvm-c/BitWriter.h>
#endif

#include "llvm_config_begin.h"

#include <llvm/IR/CFG.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/IR/Intrinsics.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/ProfDataUtils.h>
#include <llvm/IR/Verifier.h>
#include <llvm/MC/MCSubtargetInfo.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/TargetParser/Triple.h>
#include <memory>

#include "llvm_config_end.h"

#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <utility>
#include <vector>

#define TEST_COMPILE(src) DO(test_compile(src, "ir"))


class CodegenTest : public PassTest
{
protected:
  // The verify pass checks a shift count that is an integer literal. Codegen
  // checks other constants, so this program has to pass verify.
  void test_codegen_shift_error(const char* src)
  {
    set_builtin(NULL);
    DO(test_compile(src, "verify"));
    TearDown();
    SetUp();
    set_builtin(NULL);

    const char* errs[] = {"shift amount must be less than the type's width", NULL};
    DO(test_expected_errors(src, "ir", errs));
  }
};


TEST_F(CodegenTest, PointerCopyToAllowsOverlap)
{
  // A test that copies an array into itself passes without this if the C
  // library's memcpy happens to allow it.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = Array[U8]\n"
    "    a.copy_to(a, 0, 1, 1)";

  // The standard library's, because the one for tests has no copy_to.
  set_builtin(NULL);
  TEST_COMPILE(src);

  size_t moves = 0;

  for(size_t i = 0; i < compile->per_module_count; i++)
  {
    for(auto& function : *llvm::unwrap(compile->per_module_states[i].module))
    {
      if(!function.getName().starts_with("Pointer_") ||
        !function.getName().contains("_copy_to"))
        continue;

      for(auto& inst : llvm::instructions(function))
      {
        EXPECT_FALSE(llvm::isa<llvm::MemCpyInst>(inst));

        if(llvm::isa<llvm::MemMoveInst>(inst))
          moves++;
      }
    }
  }

  EXPECT_GT(moves, 0u);
}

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
      if(!function.getName().starts_with("DoNotOptimise$"))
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

TEST_F(CodegenTest, CoerceTuplePropagatesToOuterTupleAndNestedSeqs)
{
  const char* src =
    "class Boxed\n"
    "  var a: ((U64, ((U8, U8) | String val)) | None) = None\n"
    "actor Main\n"
    "  fun tag take_direct(x: ((U64, ((U8, U8) | String val)) | None)) =>\n"
    "    None\n"
    "  fun tag take_nested(\n"
    "    p: (((U64, ((U8, U8) | String val)) | None), U64)) =>\n"
    "    None\n"
    "  new create(env: Env) =>\n"
    "    let b: Boxed ref = Boxed\n"
    "    (b.a, _) = ((U64(1), (U8(2), U8(3))), \"\")\n"
    "    let p: (((U64, ((U8, U8) | String val)) | None), U64) =\n"
    "      ((U64(1), (U8(2), U8(3))), U64(0))\n"
    "    let p3: ((((U64, ((U8, U8) | String val)) | None), U64), U64) =\n"
    "      (((U64(1), (U8(2), U8(3))), U64(0)), U64(0))\n"
    "    b.a = ((((U64(1), (U8(2), U8(3))))))\n"
    "    take_direct(((U64(1), (U8(2), U8(3)))))\n"
    "    take_nested(((U64(1), (U8(2), U8(3))), U64(0)))\n"
    "    let pp: (((U64, ((U8, U8) | String val)) | None), U64) =\n"
    "      ((((U64(1), (U8(2), U8(3))))), U64(0))\n"
    "    b.a = (let k: U64 = 1; (k, (U8(2), U8(3))))\n"
    "    take_direct((let k: U64 = 1; (k, (U8(2), U8(3)))))\n"
    "    match b.a\n"
    "    | (let n: U64, (let x: U8, let y: U8)) =>\n"
    "      let _: (U64, U8, U8) = (n, x, y)\n"
    "    | (let n: U64, let s: String val) =>\n"
    "      let _: (U64, String val) = (n, s)\n"
    "    end\n";

  DO(test_compile(src, "verify"));

  ast_t* create = lookup_member("Main", "create");
  ASSERT_ID(TK_NEW, create);
  ast_t* body = ast_childidx(create, 7);
  ASSERT_ID(TK_SEQ, body);

  auto assign_rhs = [&](size_t idx) -> ast_t* {
    ast_t* stmt = ast_childidx(body, idx);
    EXPECT_EQ(TK_ASSIGN, ast_id(stmt));
    return ast_childidx(stmt, 1);
  };

  auto assign_rhs_type = [&](size_t idx) -> const char* {
    return ast_print_type(ast_type(assign_rhs(idx)), opt.strtab);
  };

  auto call_arg0 = [&](size_t idx) -> ast_t* {
    ast_t* stmt = ast_childidx(body, idx);
    EXPECT_EQ(TK_CALL, ast_id(stmt));
    ast_t* pos = ast_childidx(stmt, 1);
    return ast_child(pos);
  };

  auto call_arg0_type = [&](size_t idx) -> const char* {
    return ast_print_type(ast_type(call_arg0(idx)), opt.strtab);
  };

  const char* destr = assign_rhs_type(1);
  ASSERT_NE(nullptr, strstr(destr, "((U8 val, U8 val) | String val)"))
    << destr;
  ASSERT_EQ(nullptr, strstr(destr, "None val")) << destr;

  const char* plain = assign_rhs_type(2);
  ASSERT_NE(nullptr, strstr(plain, "((U8 val, U8 val) | String val)"))
    << plain;
  ASSERT_EQ(nullptr, strstr(plain, "None val")) << plain;

  const char* deep3 = assign_rhs_type(3);
  ASSERT_NE(nullptr, strstr(deep3, "((U8 val, U8 val) | String val)"))
    << deep3;
  ASSERT_EQ(nullptr, strstr(deep3, "None val")) << deep3;

  ast_t* seq = assign_rhs(4);
  size_t seq_depth = 0;
  while(ast_id(seq) == TK_SEQ)
  {
    const char* t = ast_print_type(ast_type(seq), opt.strtab);
    ASSERT_NE(nullptr, strstr(t, "((U8 val, U8 val) | String val)")) << t;
    seq = ast_childlast(seq);
    seq_depth++;
  }
  ASSERT_GE(seq_depth, 3u);
  ASSERT_ID(TK_TUPLE, seq);

  const char* parens_call = call_arg0_type(5);
  ASSERT_NE(nullptr, strstr(parens_call, "((U8 val, U8 val) | String val)"))
    << parens_call;

  const char* nested_call = call_arg0_type(6);
  ASSERT_NE(nullptr, strstr(nested_call, "((U8 val, U8 val) | String val)"))
    << nested_call;
  ASSERT_EQ(nullptr, strstr(nested_call, "None val")) << nested_call;

  const char* pp_type = assign_rhs_type(7);
  ASSERT_NE(nullptr, strstr(pp_type, "((U8 val, U8 val) | String val)"))
    << pp_type;
  ASSERT_EQ(nullptr, strstr(pp_type, "None val")) << pp_type;

  const char* multi_seq_assign = assign_rhs_type(8);
  ASSERT_NE(nullptr,
    strstr(multi_seq_assign, "((U8 val, U8 val) | String val)"))
    << multi_seq_assign;

  const char* multi_seq_call = call_arg0_type(9);
  ASSERT_NE(nullptr,
    strstr(multi_seq_call, "((U8 val, U8 val) | String val)"))
    << multi_seq_call;

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, CoerceTupleNestedUnionAliasAndMixedSiblings)
{
  const char* src =
    "interface Empty\n"
    "type Pair is (U8, U8)\n"
    "type Op is (Pair | String val)\n"
    "type Inner is ((U64, Op) | Bool)\n"
    "type Outer is (Inner | None)\n"
    "type Deep is ((U64, Inner) | None)\n"
    "type Mixed is (((((U64, Op) | None), U64), Op) | None)\n"
    "type Wrap is (((U64, Op), U64) | None)\n"
    "type KeepWithSibling is ((Op, Op) | None)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let x: Outer = (U64(1), (U8(2), U8(3)))\n"
    "    let y: Deep = (U64(1), (U64(2), (U8(3), U8(4))))\n"
    "    let z: Mixed = (((U64(1), (U8(2), U8(3))), U64(0)), (U8(4), U8(5)))\n"
    "    let op: Op = (U8(2), U8(3))\n"
    "    let keep: Inner = (U64(1), op)\n"
    "    let keep_sib: KeepWithSibling = (op, (U8(4), U8(5)))\n"
    "    let pair: Pair = (U8(2), U8(3))\n"
    "    let from_pair: Inner = (U64(1), pair)\n"
    "    let w: Wrap = ((U64(1), (U8(2), U8(3))), U64(0))\n"
    "    let inner: (U64, (U8, U8)) = (U64(1), (U8(2), U8(3)))\n"
    "    let wvar: Wrap = (inner, U64(0))\n"
    "    let emp: (Empty | (U64, Op)) = (U64(1), (U8(2), U8(3)))\n";

  DO(test_compile(src, "verify"));

  ast_t* create = lookup_member("Main", "create");
  ASSERT_ID(TK_NEW, create);
  ast_t* body = ast_childidx(create, 7);
  ASSERT_ID(TK_SEQ, body);

  auto assign_rhs = [&](size_t idx) -> ast_t* {
    ast_t* stmt = ast_childidx(body, idx);
    EXPECT_EQ(TK_ASSIGN, ast_id(stmt));
    return ast_childidx(stmt, 1);
  };

  const char* x_type = ast_print_type(ast_type(assign_rhs(0)), opt.strtab);
  ASSERT_NE(nullptr, strstr(x_type, "(Pair | String val)")) << x_type;

  ast_t* y_rhs = assign_rhs(1);
  const char* y_type = ast_print_type(ast_type(y_rhs), opt.strtab);
  ASSERT_NE(nullptr, strstr(y_type, "Bool val")) << y_type;
  ast_t* y_elem1 = ast_childidx(y_rhs, 1);
  const char* y_inner = ast_print_type(ast_type(y_elem1), opt.strtab);
  ASSERT_NE(nullptr, strstr(y_inner, "(Pair | String val)")) << y_inner;

  ast_t* z_rhs = assign_rhs(2);
  const char* z_type = ast_print_type(ast_type(z_rhs), opt.strtab);
  ASSERT_NE(nullptr,
    strstr(z_type, "((((U64 val, Op) | None val), U64 val^)"))
    << z_type;
  ASSERT_NE(nullptr, strstr(z_type, ", (Pair | String val))")) << z_type;
  const char* z_elem0 = ast_print_type(ast_type(ast_child(z_rhs)), opt.strtab);
  ASSERT_NE(nullptr, strstr(z_elem0, "((U64 val, Op) | None val)")) << z_elem0;

  const char* keep_type = ast_print_type(ast_type(assign_rhs(4)), opt.strtab);
  ASSERT_NE(nullptr, strstr(keep_type, "Op")) << keep_type;
  ASSERT_EQ(nullptr, strstr(keep_type, "String val")) << keep_type;

  const char* keep_sib = ast_print_type(ast_type(assign_rhs(5)), opt.strtab);
  ASSERT_NE(nullptr, strstr(keep_sib, "(Op, (Pair | String val))"))
    << keep_sib;

  const char* from_pair = ast_print_type(ast_type(assign_rhs(7)), opt.strtab);
  ASSERT_NE(nullptr, strstr(from_pair, "(Pair | String val)")) << from_pair;

  ast_t* w_rhs = assign_rhs(8);
  const char* w_type = ast_print_type(ast_type(w_rhs), opt.strtab);
  ASSERT_NE(nullptr, strstr(w_type, "(Pair | String val)")) << w_type;
  const char* w_elem0 = ast_print_type(ast_type(ast_child(w_rhs)), opt.strtab);
  ASSERT_NE(nullptr, strstr(w_elem0, "(Pair | String val)")) << w_elem0;

  const char* wvar_type = ast_print_type(ast_type(assign_rhs(10)), opt.strtab);
  ASSERT_NE(nullptr, strstr(wvar_type, "(Pair | String val)")) << wvar_type;

  const char* emp_type = ast_print_type(ast_type(assign_rhs(11)), opt.strtab);
  ASSERT_NE(nullptr, strstr(emp_type, "(Pair | String val)")) << emp_type;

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
        "let x = repeat break true until false end\n"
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
        "try\n"
          "let x: U8 =\n"
            "repeat if true then break end; 1 until false\n"
            "else error end\n"
        "end";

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

TEST_F(CodegenTest, RepeatLoopUnreachableCondWithMismatchedBreakType)
{
  const char* src =
    "actor Main\n"
      "fun f(c: Bool): USize =>\n"
        "repeat\n"
          "if c then break USize(0) else return USize(1) end\n"
        "until (if c then break \"str\" else true end) end\n"
      "fun g(c: Bool): String =>\n"
        "if c then\n"
          "repeat\n"
            "return \"a\"\n"
          "until (if c then break USize(0) else true end) end\n"
        "else\n"
          "\"b\"\n"
        "end\n"
      "new create(env: Env) =>\n"
        "f(true); g(false)";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, RepeatLoopJumpsAwayInEnclosingLoops)
{
  const char* src =
    "actor Main\n"
      "fun f(c: Bool): USize =>\n"
        "repeat\n"
          "repeat\n"
            "return USize(1)\n"
          "until (if c then break else true end) end\n"
        "until true end\n"
      "fun g(c: Bool): USize =>\n"
        "repeat\n"
          "if c then break USize(2) end\n"
          "repeat\n"
            "return USize(1)\n"
          "until (if c then break else true end) end\n"
        "until true end\n"
      "fun h(c: Bool): USize =>\n"
        "while c do\n"
          "repeat\n"
            "return USize(1)\n"
          "until (if c then break USize(0) else true end) end\n"
        "else\n"
          "USize(3)\n"
        "end\n"
      "new create(env: Env) =>\n"
        "f(true); g(true); h(false)";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest,
  RepeatLoopJumpsAwayWithExplicitElseInEnclosingLoopsRejected)
{
  const char* src =
    "actor Main\n"
      "fun f(c: Bool): USize =>\n"
        "repeat\n"
          "repeat\n"
            "return USize(1)\n"
          "until (if c then break else true end) else\n"
            "\"dead\"\n"
          "end\n"
        "until true end\n"
      "fun g(c: Bool): USize =>\n"
        "repeat\n"
          "if c then break USize(2) end\n"
          "repeat\n"
            "return USize(1)\n"
          "until (if c then break else true end) else\n"
            "\"dead\"\n"
          "end\n"
        "until true end\n"
      "fun h(c: Bool): USize =>\n"
        "while c do\n"
          "repeat\n"
            "return USize(1)\n"
          "until (if c then break USize(0) else true end) else\n"
            "\"dead\"\n"
          "end\n"
        "else\n"
          "USize(3)\n"
        "end\n"
      "new create(env: Env) =>\n"
        "f(true); g(true); h(false)";

  const char* errs[] = {
    "unreachable code",
    "unreachable code",
    "unreachable code",
    NULL};
  DO(test_expected_errors(src, "ir", errs));
}

// The weights of each branch in Main's `f` that either continues a match case or
// leaves it. The entry is empty for a branch without weights.
static void case_branch_weights(llvm::Module* module,
  std::vector<std::vector<uint32_t>>& weights)
{
  for(auto& function : *module)
  {
    if(function.getName().find("Main$box_f") == llvm::StringRef::npos)
      continue;

    for(auto& block : function)
    {
      auto* br = llvm::dyn_cast_or_null<llvm::CondBrInst>(
        block.getTerminator());

      if((br == nullptr) ||
        !br->getSuccessor(0)->getName().starts_with("pattern_continue"))
        continue;

      llvm::SmallVector<uint32_t, 2> w;
      llvm::extractBranchWeights(*br, w);
      weights.push_back(std::vector<uint32_t>(w.begin(), w.end()));
    }
  }
}

static const std::vector<uint32_t> likely_weights =
  {PONY_BRANCHWEIGHT_LIKELY, PONY_BRANCHWEIGHT_UNLIKELY};
static const std::vector<uint32_t> unlikely_weights =
  {PONY_BRANCHWEIGHT_UNLIKELY, PONY_BRANCHWEIGHT_LIKELY};

TEST_F(CodegenTest, MatchCaseAnnotationWeightsEveryBranchOfTheCase)
{
  struct
  {
    const char* type;
    const char* pattern;
    const char* arg;
  } cases[] = {
    // A capture, with and without parentheses.
    {"(U32 | None)", "let n: None", "None"},
    {"(U32 | None)", "(let n: None)", "None"},
    {"(U32 | None)", "((let n: None))", "None"},
    // A value of a static type, with and without parentheses, and one of a
    // dynamic type.
    {"U32", "U32(1)", "1"},
    {"U32", "(U32(1))", "1"},
    {"(U32 | None)", "(U32(1))", "None"},
    // A tuple that needs a test of its size.
    {"((U32, String) | (U32, Bool) | None)", "(let u: U32, let s: String)",
      "None"},
    {"((U32, String) | (U32, Bool) | None)", "(U32(1), let s: String)",
      "None"},
    {"((U32, String) | (U32, Bool) | None)", "(_, _)", "None"},
    {"(((U32, U32), U32) | None)", "((_, _), _)", "None"},
    // A capture of a union, and a value whose eq takes a tuple.
    {"((U32, String) | (U32, Bool) | None)", "let t: ((U32, String) | None)",
      "None"},
    {"((U32, String) | (U32, Bool) | None)", "P", "None"},
    // A tuple of a known size.
    {"(U32, (String | None))", "(let u: U32, let s: String)", "(1, None)"},
    {"(U32, U32)", "(U32(1), _)", "(1, 2)"},
    // A tuple in a tuple.
    {"((U32, (U32 | None)), U32)", "((U32(1), let n: None), U32(2))",
      "((1, None), 2)"},
    // A guard, with patterns that need no test and one that does.
    {"U32", "let u: U32 if u == 5", "1"},
    {"(U32, U32)", "(let u: U32, _) if u == 5", "(1, 2)"},
    {"(U32 | None)", "let u: U32 if u == 5", "None"}
  };

  for(auto& test : cases)
  {
    for(bool likely : {true, false})
    {
      std::string src = std::string("primitive P\n"
        "  fun eq(that: (U32, String)): Bool => that._1 == 1\n"
        "actor Main\n  fun f(x: ") + test.type +
        "): U8 =>\n    match x\n    | " +
        (likely ? "\\likely\\ " : "\\unlikely\\ ") + test.pattern +
        " => 1\n    else 0 end\n"
        "  new create(env: Env) => f(" + test.arg + ")\n";
      SCOPED_TRACE(src);

      TEST_COMPILE(src.c_str());

      std::vector<std::vector<uint32_t>> weights;
      case_branch_weights(llvm::unwrap(compile->module), weights);

      EXPECT_FALSE(weights.empty());

      for(auto& w : weights)
        EXPECT_EQ(likely ? likely_weights : unlikely_weights, w);
    }
  }
}

TEST_F(CodegenTest, MatchCaseAnnotationLeavesOtherCasesAlone)
{
  const char* src =
    "actor Main\n"
    "  fun f(x: (U32 | (U32, String) | (U32, Bool))): U8 =>\n"
    "    match x\n"
    "    | \\likely\\ (let u: U32, let s: String) => 1\n"
    "    | \\unlikely\\ (let u: U32, let b: Bool) => 2\n"
    "    | (let u: U32) if u == 5 => 3\n"
    "    else 0 end\n"
    "  new create(env: Env) => f(1)\n";

  TEST_COMPILE(src);

  std::vector<std::vector<uint32_t>> weights;
  case_branch_weights(llvm::unwrap(compile->module), weights);

  // The branches come in the order of the cases.
  auto it = weights.begin();
  ASSERT_TRUE((it != weights.end()) && (*it == likely_weights));

  while((it != weights.end()) && (*it == likely_weights))
    it++;

  ASSERT_TRUE((it != weights.end()) && (*it == unlikely_weights));

  while((it != weights.end()) && (*it == unlikely_weights))
    it++;

  ASSERT_TRUE(it != weights.end());

  for(; it != weights.end(); it++)
    ASSERT_TRUE(it->empty());
}

TEST_F(CodegenTest, MatchCaseAnnotationLeavesNestedMatchesAlone)
{
  // The outer match is exhaustive and its pattern needs no test, so every branch
  // that continues a case or leaves it is in the nested match.
  const char* src =
    "actor Main\n"
    "  fun f(x: U32): U8 =>\n"
    "    match x\n"
    "    | \\likely\\ let u: U32 => match u | (U32(5)) => 1 else 0 end\n"
    "    end\n"
    "  new create(env: Env) => f(1)\n";

  TEST_COMPILE(src);

  std::vector<std::vector<uint32_t>> weights;
  case_branch_weights(llvm::unwrap(compile->module), weights);

  ASSERT_FALSE(weights.empty());

  for(auto& w : weights)
    ASSERT_TRUE(w.empty());
}

TEST_F(CodegenTest, RepeatLoopBodyContinueEmitsCondBlockBranch)
{
  const char* src =
    "actor Main\n"
      "fun f(c: Bool): USize =>\n"
        "repeat\n"
          "if c then continue end\n"
          "return USize(0)\n"
        "until not c else\n"
          "USize(1)\n"
        "end\n"
      "new create(env: Env) =>\n"
        "f(false)";

  TEST_COMPILE(src);

  auto module = llvm::unwrap(compile->module);
  bool found_cond = false;

  for(auto& function : *module)
  {
    if(function.getName().find("Main$box_f") == llvm::StringRef::npos)
      continue;

    for(auto& block : function)
    {
      if(block.getName().starts_with("repeat_cond"))
      {
        found_cond = true;
        ASSERT_TRUE(llvm::isa<llvm::CondBrInst>(block.getTerminator()));
      }
    }
  }

  ASSERT_TRUE(found_cond);
}

TEST_F(CodegenTest, RepeatLoopCondContinueEmitsCondBlockBranch)
{
  const char* src =
    "actor Main\n"
      "fun f(c: Bool): USize =>\n"
        "repeat\n"
          "USize(0)\n"
        "until (if c then continue else true end) else\n"
          "USize(1)\n"
        "end\n"
      "new create(env: Env) =>\n"
        "f(false)";

  TEST_COMPILE(src);

  auto module = llvm::unwrap(compile->module);
  bool found_cond = false;

  for(auto& function : *module)
  {
    if(function.getName().find("Main$box_f") == llvm::StringRef::npos)
      continue;

    for(auto& block : function)
    {
      if(block.getName().starts_with("repeat_cond"))
      {
        found_cond = true;
        ASSERT_TRUE(llvm::isa<llvm::CondBrInst>(block.getTerminator()));
      }
    }
  }

  ASSERT_TRUE(found_cond);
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
  // In the one function that calls `memcpy`: the alloca that the first call
  // receives has no `lifetime.end` before the last call. A test program
  // passes the address of a local to the first call and uses the pointer in
  // the last.
  void expect_local_storage_until_last_memcpy(llvm::Module* module)
  {
    size_t functions = 0;

    for(auto& function : *module)
    {
      llvm::Value* local = nullptr;
      size_t calls = 0;
      size_t ends = 0;
      size_t ends_before_last_call = 0;

      for(auto& block : function)
      {
        for(auto& inst : block)
        {
          auto intrinsic = llvm::dyn_cast<llvm::IntrinsicInst>(&inst);

          if((intrinsic != nullptr) &&
            (intrinsic->getIntrinsicID() == llvm::Intrinsic::lifetime_end))
          {
            if((local != nullptr) &&
              (intrinsic->getArgOperand(0)->stripPointerCasts() == local))
              ends++;

            continue;
          }

          auto call = llvm::dyn_cast<llvm::CallInst>(&inst);

          if((call == nullptr) || (call->getCalledFunction() == nullptr) ||
            (call->getCalledFunction()->getName() != "memcpy"))
            continue;

          if(local == nullptr)
          {
            local = call->getArgOperand(0)->stripPointerCasts();
            ASSERT_TRUE(llvm::isa<llvm::AllocaInst>(local));
          }

          calls++;
          ends_before_last_call = ends;
        }
      }

      if(calls == 0)
        continue;

      functions++;
      ASSERT_EQ(calls, 2u);
      ASSERT_EQ(ends_before_last_call, 0u);
    }

    ASSERT_EQ(functions, 1u);
  }
}

TEST_F(CodegenTest, ElementOfATupleConditionDoesNotBoxTheOthers)
{
  // The first element is an Any val in the condition, and a U64 in the value.
  const char* src =
    "primitive P\n"
    "  fun second[A: Any val](a: A): U64 =>\n"
    "    iftype A <: (Any val, U64) then a._2 else 0 end\n"
    "actor Main\n"
    "  new create(env: Env) => P.second[(U64, U64)]((1, 2))";

  TEST_COMPILE(src);
  auto module = llvm::unwrap(compile->module);
  bool found = false;

  for(auto& function : *module)
  {
    if(function.isDeclaration() || !function.getName().contains("_second_"))
      continue;

    found = true;

    for(auto& block : function)
    {
      for(auto& inst : block)
      {
        auto call = llvm::dyn_cast<llvm::CallInst>(&inst);

        if((call != nullptr) && (call->getCalledFunction() != nullptr))
          EXPECT_FALSE(call->getCalledFunction()->getName().starts_with(
            "pony_alloc"));
      }
    }
  }

  ASSERT_TRUE(found);
}

TEST_F(CodegenTest, SubExpressionLocalStorageLastsUntilTheCall)
{
  // The argument declares `e` and passes its address. The argument's scope
  // ends before the call, and the call writes `e`, so the storage of `e` must
  // not end before the call.
  const char* src =
    "use @frexp[F64](value: F64, exponent: Pointer[U32])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @frexp(8.0, var e: U32 = 0; addressof e)";

  TEST_COMPILE(src);

  auto module = llvm::unwrap(compile->module);
  size_t calls = 0;

  for(auto& function : *module)
  {
    for(auto& block : function)
    {
      llvm::SmallPtrSet<llvm::Value*, 4> ended;

      for(auto& inst : block)
      {
        auto intrinsic = llvm::dyn_cast<llvm::IntrinsicInst>(&inst);

        if((intrinsic != nullptr) &&
          (intrinsic->getIntrinsicID() == llvm::Intrinsic::lifetime_end))
        {
          ended.insert(intrinsic->getArgOperand(0)->stripPointerCasts());
          continue;
        }

        auto call = llvm::dyn_cast<llvm::CallInst>(&inst);

        if((call == nullptr) || (call->getCalledFunction() == nullptr) ||
          (call->getCalledFunction()->getName() != "frexp"))
          continue;

        calls++;
        auto exponent = call->getArgOperand(1)->stripPointerCasts();
        ASSERT_TRUE(llvm::isa<llvm::AllocaInst>(exponent));
        ASSERT_EQ(ended.count(exponent), 0u);
      }
    }
  }

  ASSERT_EQ(calls, 1u);
}

TEST_F(CodegenTest, FieldInitialiserLocalStorageLastsUntilTheConstructorBody)
{
  // The initialiser declares `e` and gives the field a pointer to it. The
  // constructor body uses the pointer, so the storage of `e` must not end
  // before the body's call.
  const char* src =
    "use @memcpy[Pointer[U32]](dst: Pointer[U32], src: Pointer[U32],\n"
    "  n: USize)\n"
    "class Foo\n"
    "  let p: Pointer[U32] =\n"
    "    (var e: U32 = 7; @memcpy(addressof e, addressof e, USize(0)))\n"
    "  new create() =>\n"
    "    @memcpy(p, p, USize(0))\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Foo";

  TEST_COMPILE(src);

  DO(expect_local_storage_until_last_memcpy(llvm::unwrap(compile->module)));
}

TEST_F(CodegenTest, LiteralFieldInitialiserLocalStorageLastsUntilALaterCall)
{
  const char* src =
    "use @memcpy[Pointer[U32]](dst: Pointer[U32], src: Pointer[U32],\n"
    "  n: USize)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let o = object\n"
    "      let p: Pointer[U32] =\n"
    "        (var e: U32 = 7; @memcpy(addressof e, addressof e, USize(0)))\n"
    "    end\n"
    "    @memcpy(o.p, o.p, USize(0))";

  TEST_COMPILE(src);
  DO(expect_local_storage_until_last_memcpy(llvm::unwrap(compile->module)));
}

TEST_F(CodegenTest, SubExpressionLocalStorageLastsAfterAContinue)
{
  const char* src =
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
    "    @memcpy(p, p, USize(0))";

  TEST_COMPILE(src);
  DO(expect_local_storage_until_last_memcpy(llvm::unwrap(compile->module)));
}

TEST_F(CodegenTest, SubExpressionLocalStorageLastsAfterABreak)
{
  // The `break` leaves the sub-expression's scope. The call after the loop
  // uses the pointer to `e`.
  const char* src =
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
    "    @memcpy(p, p, USize(0))";

  TEST_COMPILE(src);
  DO(expect_local_storage_until_last_memcpy(llvm::unwrap(compile->module)));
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
  auto* fn = find_defined_function_with_prefix(*module, "Main$tag_create");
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
  auto* fn = find_defined_function_with_prefix(*module, "Main$tag_create");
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

TEST_F(CodegenTest, WhileConditionLocalUsedInElse)
{
  const char* src =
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
    "    end";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Main$box_run");
  ASSERT_NE(fn, nullptr);

  const auto* x = find_entry_alloca(*fn, "x");
  const auto* b = find_entry_alloca(*fn, "b");
  ASSERT_NE(x, nullptr);
  ASSERT_NE(b, nullptr);

  auto x_audit = audit_alloca_lifetime(*fn, x);
  EXPECT_EQ(x_audit.start_count, 0u);
  EXPECT_EQ(x_audit.end_count, 0u);

  auto b_audit = audit_alloca_lifetime(*fn, b);
  EXPECT_EQ(b_audit.start_count, 1u);
  EXPECT_EQ(b_audit.end_count, 1u);
  EXPECT_FALSE(b_audit.access_while_dead);
  EXPECT_FALSE(b_audit.start_while_alive);
  EXPECT_FALSE(b_audit.end_while_dead);
}

TEST_F(CodegenTest, WhileConditionLocalUsedInElseAfterBreak)
{
  const char* src =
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
    "    end";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Main$box_run");
  ASSERT_NE(fn, nullptr);

  const auto* x = find_entry_alloca(*fn, "x");
  ASSERT_NE(x, nullptr);

  auto audit = audit_alloca_lifetime(*fn, x);
  EXPECT_EQ(audit.start_count, 0u);
  EXPECT_EQ(audit.end_count, 0u);
}

TEST_F(CodegenTest, WhileConditionLocalWithTryUsedInElse)
{
  const char* src =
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
    "    end";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Main$box_run");
  ASSERT_NE(fn, nullptr);

  const auto* x = find_entry_alloca(*fn, "x");
  ASSERT_NE(x, nullptr);

  auto audit = audit_alloca_lifetime(*fn, x);
  EXPECT_EQ(audit.start_count, 0u);
  EXPECT_EQ(audit.end_count, 0u);
}

TEST_F(CodegenTest, WhileConditionLocalWithPartialCallUsedInElse)
{
  const char* src =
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
    "    end";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Main$box_run");
  ASSERT_NE(fn, nullptr);

  const auto* x = find_entry_alloca(*fn, "x");
  const auto* n = find_entry_alloca(*fn, "n");
  ASSERT_NE(x, nullptr);
  ASSERT_NE(n, nullptr);

  auto x_audit = audit_alloca_lifetime(*fn, x);
  EXPECT_EQ(x_audit.start_count, 0u);
  EXPECT_EQ(x_audit.end_count, 0u);

  auto n_audit = audit_alloca_lifetime(*fn, n);
  EXPECT_EQ(n_audit.start_count, 1u);
  EXPECT_EQ(n_audit.end_count, 1u);
  EXPECT_FALSE(n_audit.access_while_dead);
  EXPECT_FALSE(n_audit.start_while_alive);
  EXPECT_FALSE(n_audit.end_while_dead);
}

TEST_F(CodegenTest, WhileConditionLocalWithContinueLifetimes)
{
  const char* src =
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
    "    end";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Main$box_run");
  ASSERT_NE(fn, nullptr);

  const auto* x = find_entry_alloca(*fn, "x");
  ASSERT_NE(x, nullptr);

  auto audit = audit_alloca_lifetime(*fn, x);
  EXPECT_EQ(audit.start_count, 0u);
  EXPECT_EQ(audit.end_count, 0u);
}

TEST_F(CodegenTest, WhileConditionUninitializedVarLifetimes)
{
  const char* src =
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
    "    end";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Main$box_run");
  ASSERT_NE(fn, nullptr);

  const auto* x = find_entry_alloca(*fn, "x");
  ASSERT_NE(x, nullptr);

  auto audit = audit_alloca_lifetime(*fn, x);
  EXPECT_EQ(audit.start_count, 0u);
  EXPECT_EQ(audit.end_count, 0u);
}

TEST_F(CodegenTest, WhileConditionLocalConsumedBeforeValueBreakLifetimes)
{
  const char* src =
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
    "    end";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Main$box_run");
  ASSERT_NE(fn, nullptr);

  const auto* a = find_entry_alloca(*fn, "a");
  ASSERT_NE(a, nullptr);

  auto audit = audit_alloca_lifetime(*fn, a);
  EXPECT_EQ(audit.start_count, 0u);
  EXPECT_EQ(audit.end_count, 0u);
}

TEST_F(CodegenTest, WhileConditionLocalAfterConditionalBreakLifetimes)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"
    "  fun run(c: Bool): U64 =>\n"
    "    while if c then break end; let x: U64 = 1; false do\n"
    "      x\n"
    "    else\n"
    "      0\n"
    "    end";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Main$box_run");
  ASSERT_NE(fn, nullptr);

  const auto* x = find_entry_alloca(*fn, "x");
  ASSERT_NE(x, nullptr);

  auto audit = audit_alloca_lifetime(*fn, x);
  EXPECT_EQ(audit.start_count, 0u);
  EXPECT_EQ(audit.end_count, 0u);
}

TEST_F(CodegenTest, WhileConditionArrayLiteralAfterConditionalBreakLifetimes)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"
    "  fun run(c: Bool) =>\n"
    "    while if c then break end; [as U8: 1] is [as U8: 2] do\n"
    "      None\n"
    "    else\n"
    "      None\n"
    "    end";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Main$box_run");
  ASSERT_NE(fn, nullptr);

  size_t array_allocas = 0;
  for(const auto& inst : fn->getEntryBlock())
  {
    const auto* alloca = llvm::dyn_cast<llvm::AllocaInst>(&inst);
    if((alloca == nullptr) || !alloca->getName().starts_with("$"))
      continue;

    auto audit = audit_alloca_lifetime(*fn, alloca);
    EXPECT_EQ(audit.start_count, 0u);
    EXPECT_EQ(audit.end_count, 0u);
    array_allocas++;
  }
  ASSERT_EQ(array_allocas, 2u);
}

TEST_F(CodegenTest, IfConditionUninitializedVarAndConsumeLifetimes)
{
  const char* src =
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
    "    acc";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Main$box_run");
  ASSERT_NE(fn, nullptr);

  const auto* x = find_entry_alloca(*fn, "x");
  const auto* a = find_entry_alloca(*fn, "a");
  const auto* b = find_entry_alloca(*fn, "b");
  const auto* tb = find_entry_alloca(*fn, "tb");
  ASSERT_NE(x, nullptr);
  ASSERT_NE(a, nullptr);
  ASSERT_NE(b, nullptr);
  ASSERT_NE(tb, nullptr);

  for(const auto* local : {x, a, b})
  {
    auto audit = audit_alloca_lifetime(*fn, local);
    EXPECT_EQ(audit.start_count, 0u);
    EXPECT_EQ(audit.end_count, 0u);
  }

  auto tb_audit = audit_alloca_lifetime(*fn, tb);
  EXPECT_EQ(tb_audit.start_count, 1u);
  EXPECT_EQ(tb_audit.end_count, 1u);
  EXPECT_FALSE(tb_audit.access_while_dead);
  EXPECT_FALSE(tb_audit.start_while_alive);
  EXPECT_FALSE(tb_audit.end_while_dead);
}

TEST_F(CodegenTest, IfConditionShortCircuitTryElseIfAndConstantLifetimes)
{
  const char* src =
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
    "    acc";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Main$box_run");
  ASSERT_NE(fn, nullptr);

  const auto* x = find_entry_alloca(*fn, "x");
  const auto* a = find_entry_alloca(*fn, "a");
  const auto* y = find_entry_alloca(*fn, "y");
  const auto* e = find_entry_alloca(*fn, "e");
  const auto* z = find_entry_alloca(*fn, "z");
  ASSERT_NE(x, nullptr);
  ASSERT_NE(a, nullptr);
  ASSERT_NE(y, nullptr);
  ASSERT_NE(e, nullptr);
  ASSERT_NE(z, nullptr);

  for(const auto* local : {x, a, y, e, z})
  {
    auto audit = audit_alloca_lifetime(*fn, local);
    EXPECT_EQ(audit.start_count, 0u);
    EXPECT_EQ(audit.end_count, 0u);
  }
}

TEST_F(CodegenTest, ParenthesizedSubExprInConditionKeepsLocalStorage)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(true)\n"
    "  fun run(c: Bool): U64 =>\n"
    "    if (var s: U64 = 0; if c then s = 1 end; s == 1) then\n"
    "      1\n"
    "    else\n"
    "      0\n"
    "    end";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Main$box_run");
  ASSERT_NE(fn, nullptr);

  const auto* s = find_entry_alloca(*fn, "s");
  ASSERT_NE(s, nullptr);

  auto s_audit = audit_alloca_lifetime(*fn, s);
  EXPECT_EQ(s_audit.start_count, 1u);
  EXPECT_EQ(s_audit.end_count, 0u);
  EXPECT_FALSE(s_audit.access_while_dead);
  EXPECT_FALSE(s_audit.start_while_alive);
  EXPECT_FALSE(s_audit.end_while_dead);
}

TEST_F(CodegenTest, ConditionUnionTupleDestructureLifetimes)
{
  const char* src =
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
    "    r1 + r2 + r3";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Main$box_run");
  ASSERT_NE(fn, nullptr);

  const auto* a = find_entry_alloca(*fn, "a");
  const auto* b = find_entry_alloca(*fn, "b");
  const auto* wa = find_entry_alloca(*fn, "wa");
  const auto* wb = find_entry_alloca(*fn, "wb");
  const auto* ma = find_entry_alloca(*fn, "ma");
  const auto* mb = find_entry_alloca(*fn, "mb");
  ASSERT_NE(a, nullptr);
  ASSERT_NE(b, nullptr);
  ASSERT_NE(wa, nullptr);
  ASSERT_NE(wb, nullptr);
  ASSERT_NE(ma, nullptr);
  ASSERT_NE(mb, nullptr);

  for(const auto* local : {a, b, wa, wb, ma, mb})
  {
    auto audit = audit_alloca_lifetime(*fn, local);
    EXPECT_EQ(audit.start_count, 0u);
    EXPECT_EQ(audit.end_count, 0u);
  }
}

TEST_F(CodegenTest, MatchGuardLocalLifetimes)
{
  const char* src =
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
    "    r1 + r2 + r3";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Main$box_run");
  ASSERT_NE(fn, nullptr);

  const auto* gx = find_entry_alloca(*fn, "gx");
  const auto* ga = find_entry_alloca(*fn, "ga");
  const auto* gl = find_entry_alloca(*fn, "gl");
  const auto* v1 = find_entry_alloca(*fn, "v1");
  const auto* body_local = find_entry_alloca(*fn, "body_local");
  ASSERT_NE(gx, nullptr);
  ASSERT_NE(ga, nullptr);
  ASSERT_NE(gl, nullptr);
  ASSERT_NE(v1, nullptr);
  ASSERT_NE(body_local, nullptr);

  for(const auto* local : {gx, ga, gl})
  {
    auto audit = audit_alloca_lifetime(*fn, local);
    EXPECT_EQ(audit.start_count, 0u);
    EXPECT_EQ(audit.end_count, 0u);
  }

  for(const auto* local : {v1, body_local})
  {
    auto audit = audit_alloca_lifetime(*fn, local);
    EXPECT_EQ(audit.start_count, 1u);
    EXPECT_EQ(audit.end_count, 1u);
    EXPECT_FALSE(audit.access_while_dead);
    EXPECT_FALSE(audit.start_while_alive);
    EXPECT_FALSE(audit.end_while_dead);
  }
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
    "Main$ref_repeated");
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
    "Main$ref_recv_consume");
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
  auto* fn = find_defined_function_with_prefix(*module, "Main$tag_create");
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
  auto* fn = find_defined_function_with_prefix(*module, "Main$ref_run");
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
  // Dynamic tuple matching emits a boxed and an inline path for each element
  // that isn't a tuple. An inner tuple has one path for both.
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

  auto* flat_fn = find_defined_function_with_prefix(*module, "Main$box_flat");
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
    "Main$box_nested");
  ASSERT_NE(nested_fn, nullptr);
  const auto* na = find_entry_alloca(*nested_fn, "na");
  const auto* nb = find_entry_alloca(*nested_fn, "nb");
  const auto* nc = find_entry_alloca(*nested_fn, "nc");
  ASSERT_NE(na, nullptr);
  ASSERT_NE(nb, nullptr);
  ASSERT_NE(nc, nullptr);

  auto na_audit = audit_alloca_lifetime(*nested_fn, na);
  EXPECT_EQ(na_audit.start_count, 2u);
  EXPECT_EQ(na_audit.end_count, 1u);
  EXPECT_FALSE(na_audit.access_while_dead);
  EXPECT_FALSE(na_audit.start_while_alive);
  EXPECT_FALSE(na_audit.end_while_dead);

  auto nb_audit = audit_alloca_lifetime(*nested_fn, nb);
  EXPECT_EQ(nb_audit.start_count, 2u);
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

// codegen_pass_init normalizes an explicitly provided triple, so a triple
// without a vendor means the same as the full triple.
TEST(CodegenPassInitTest, ExplicitTripleIsNormalized)
{
  struct TripleCase
  {
    const char* given;
    const char* normalized;
    bool is_linux;
    bool is_musl;
  };

  const TripleCase cases[] = {
    {"x86_64-linux-musl", "x86_64-unknown-linux-musl", true, true},
    {"x86_64-linux-gnu", "x86_64-unknown-linux-gnu", true, false},
    {"aarch64-linux-gnu", "aarch64-unknown-linux-gnu", true, false},
    {"armv7-linux-musleabihf", "armv7-unknown-linux-musleabihf", true, true},
    {"x86_64-unknown-linux-gnu", "x86_64-unknown-linux-gnu", true, false},
    {"x86_64-pc-linux-gnu", "x86_64-pc-linux-gnu", true, false},
    {"x86_64-unknown-freebsd", "x86_64-unknown-freebsd", false, false},
  };

  for(const TripleCase& c : cases)
  {
    pass_opt_t opt;
    pass_opt_init(&opt);
    opt.argv0 = test_argv0;
    opt.triple = const_cast<char*>(c.given);
    ASSERT_TRUE(codegen_pass_init(&opt)) << c.given;
    EXPECT_STREQ(opt.triple, c.normalized) << c.given;
    EXPECT_EQ(c.is_linux, target_is_linux(opt.triple)) << c.given;
    EXPECT_EQ(c.is_musl, target_libc_is_musl(&opt)) << c.given;
    codegen_pass_cleanup(&opt);
    pass_opt_done(&opt);
  }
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
    "    let a: U128 = 1 << (0x1_0000_0000_0000_0000 + 5)\n"
    "    env.out.print(a.string())";

  DO(test_codegen_shift_error(src));
}


TEST_F(CodegenTest, ShiftRight128BitOversize)
{
  // Regression test for https://github.com/ponylang/ponyc/issues/6423
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: I128 = I128.min_value() >> (0x1_0000_0000_0000_0000 + 1)\n"
    "    env.out.print(a.string())";

  DO(test_codegen_shift_error(src));
}


TEST_F(CodegenTest, ShiftLeft128BitExact2to64)
{
  // Regression test for https://github.com/ponylang/ponyc/issues/6423
  //
  // Shift amount of exactly 2^64: the low 64 bits are all zero, so the old
  // truncation produced 0, which passed the width check (0 < 128).
  //
  // The amount is a sum because a 128-bit multiplication is a method call on
  // platforms without native 128-bit integers, so its result isn't a constant.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: U128 =\n"
    "      1 << (0x8000_0000_0000_0000 + 0x8000_0000_0000_0000)\n"
    "    env.out.print(a.string())";

  DO(test_codegen_shift_error(src));
}


TEST_F(CodegenTest, ShiftByAConstantExpressionOversize)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: U32 = U32(1) << (8 * 5)\n"
    "    env.out.print(a.string())";

  DO(test_codegen_shift_error(src));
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

// The export header names a parameter of a method the compiler adds by the
// name a user sees.
TEST_F(CodegenTest, ExportHeaderUsesNiceNameOfSynthesizedParam)
{
  char tmpl[] = "/tmp/ponyc_export_header_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string dir = tmpl;
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{dir};
  opt.output = dir.c_str();
  opt.bin_name = "header";

  const char* src =
    "primitive \\c_api\\ Math\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);

  FILE* fp = fopen((dir + "/header_export.h").c_str(), "r");
  ASSERT_NE(fp, nullptr);
  std::string text;
  char buf[256];
  size_t n;
  while((n = fread(buf, 1, sizeof(buf), fp)) > 0)
    text.append(buf, n);
  fclose(fp);

  EXPECT_NE(text.find("extern bool Math_eq(void* /* that */);"),
    std::string::npos) << text;
  EXPECT_NE(text.find("extern bool Math_ne(void* /* that */);"),
    std::string::npos) << text;
}

static std::vector<llvm::Module*> program_modules(compile_t* compile);

// The symbol of an export of the program's own package has only letters, digits
// and underscores. The symbol of each of these functions and tables has to have
// some other character in it. That includes the ones for types without \c_api\,
// because an export can look like another type's name and method.
TEST_F(CodegenTest, SymbolsAreNotExportNames)
{
  char tmpl[] = "/tmp/ponyc_export_symbols_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string dir = tmpl;
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{dir};
  opt.output = dir.c_str();
  opt.bin_name = "symbols";

  const char* src =
    "trait T\n"
    "  fun f(x: U8): Any val\n"

    "class \\c_api\\ Exported is T\n"
    "  fun f(x: (U8 | None)): Any val => x\n"
    "  fun ref g() => None\n"
    "  fun @bare() => None\n"

    "actor \\c_api\\ ExportedActor\n"
    "  be behaviour() => None\n"
    "  fun tag h() => None\n"

    "primitive P\n"
    "  fun _init() => None\n"
    "  fun _final() => None\n"

    "class val _Private\n"
    "  let s: String = \"s\"\n"

    "class Generic[A: Any val] is T\n"
    "  let a: A\n"
    "  let pair: (A, String)\n"
    "  new create(a': A, s: String) => a = a'; pair = (a', s)\n"
    "  fun f(x: (U8 | None)): Any val => a\n"
    "  fun ref method[B: Any val](b: B): (A | B) => b\n"

    "actor GenericActor[A: Any val]\n"
    "  let a: A\n"
    "  new create(a': A) => a = a'\n"
    "  be behaviour(x: A) => None\n"
    "  be take_tag(x: Any tag) => None\n"

    "struct S\n"
    "  var x: U8 = 1\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let g = Generic[_Private](_Private, \"\")\n"
    "    g.method[U8](1)\n"
    "    let gt: T ref = g\n"
    "    gt.f(1)\n"
    "    GenericActor[_Private](_Private).behaviour(_Private)\n"
    "    let number: Any val = U64(1)\n"
    "    let pair: Any val = (U64(1), _Private)\n"
    "    match pair | (let x: U64, let y: _Private) => None end\n"
    "    let s: S = S\n"
    "    let opaque: Any tag = (U64(1), U8(2))\n"
    "    GenericActor[_Private](_Private).take_tag(opaque)\n"
    "    let e: Exported ref = Exported\n"
    "    let t: T ref = e\n"
    "    t.f(1)\n"
    "    e.f(None)\n"
    "    e.g()\n"
    "    Exported.bare()\n"
    "    let a = ExportedActor\n"
    "    a.behaviour()\n"
    "    a.h()\n"
    "    P";

  TEST_COMPILE(src);

  auto can_be_export = [](const std::string& name)
  {
    return name.find_first_not_of(
      "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") ==
      std::string::npos;
  };

  bool forwarding = false;
  bool bare = false;
  bool behaviour = false;
  bool constructor = false;
  bool function = false;

  for(const char* name : {"Exported", "ExportedActor", "Generic__Private_val",
    "GenericActor__Private_val"})
  {
    reach_type_t* t = reach_type_name(compile->reach, name, &opt);
    ASSERT_NE(t, nullptr) << name;

    size_t i = HASHMAP_BEGIN;
    reach_method_name_t* n;

    while((n = reach_method_names_next(&t->methods, &i)) != NULL)
    {
      size_t j = HASHMAP_BEGIN;
      reach_method_t* m;

      while((m = reach_mangled_next(&n->r_mangled, &j)) != NULL)
      {
        EXPECT_FALSE(can_be_export(m->full_name)) << m->full_name;

        if(m->forwarding)
          forwarding = true;
        else if(m->cap == TK_AT)
          bare = true;
        else if(n->id == TK_BE)
          behaviour = true;
        else if(n->id == TK_NEW)
          constructor = true;
        else
          function = true;
      }
    }
  }

  EXPECT_TRUE(forwarding);
  EXPECT_TRUE(bare);
  EXPECT_TRUE(behaviour);
  EXPECT_TRUE(constructor);
  EXPECT_TRUE(function);

  for(LLVMValueRef fun : {compile->primitives_init, compile->primitives_final})
  {
    ASSERT_NE(fun, nullptr);
    EXPECT_FALSE(can_be_export(LLVMGetValueName(fun))) << LLVMGetValueName(fun);
  }

  std::set<std::string> kinds;
  bool trace_tag = false;

  auto check = [&](llvm::StringRef name)
  {
    // An export's name ends in an underscore and a method name, and this one
    // doesn't.
    if(name == "__NumSizeTable")
      return;

    EXPECT_FALSE(can_be_export(name.str())) << name.str();

    kinds.insert(name.substr(name.rfind('$') + 1).str());
    trace_tag |= name.contains("TraceTag");
  };

  for(auto* m : program_modules(compile))
  {
    for(auto& fn : *m)
    {
      // Skip the declarations of C functions.
      if(!fn.isDeclaration() || (fn.getMetadata(PONY_MD_ABI) != nullptr))
        check(fn.getName());
    }

    for(auto& global : m->globals())
    {
      if(global.hasName())
        check(global.getName());
    }
  }

  EXPECT_TRUE(trace_tag);

  for(const char* kind : {"Alloc", "Trace", "Dispatch", "GetBehaviourName",
    "Desc", "Traits", "Fields", "Inst"})
    EXPECT_EQ(kinds.count(kind), 1u) << kind;
}

TEST_F(CodegenTest, ExportHeaderOverriddenDefaultUsesLiveSpecialization)
{
  char tmpl[] = "/tmp/ponyc_export_overridden_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string dir = tmpl;
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{dir};
  opt.output = dir.c_str();
  opt.bin_name = "overridden";

  const char* src =
    "trait TFallback[A: Any val, B: Any val]\n"
    "  fun f(): (U64 | (U64, U64)) ? => error\n"
    "  fun f(): (U64, U64) iftype B <: String ? => error\n"
    "  fun f(): U64 iftype A <: U8 => 42\n"

    "primitive PFallback[B: Any val] is TFallback[U8, B]\n"
    "type \\c_api\\ ExportFallback is PFallback[U16]\n"

    "trait TEarlier[A: Any val, B: Any val]\n"
    "  fun g(): (U64 | (U64, U64)) ? => error\n"
    "  fun g(): U64 iftype B <: U8 => 7\n"
    "  fun g(): (U64, U64) iftype A <: U8 ? => error\n"

    "primitive PEarlier[B: Any val] is TEarlier[U8, B]\n"
    "type \\c_api\\ ExportEarlier is PEarlier[U8]\n"

    "actor Main\n"
    "  new create(env: Env) => None";

  TEST_COMPILE(src);

  FILE* fp = fopen((dir + "/overridden_export.h").c_str(), "r");
  ASSERT_NE(fp, nullptr);
  std::string text;
  char buf[256];
  size_t n;
  while((n = fread(buf, 1, sizeof(buf), fp)) > 0)
    text.append(buf, n);
  fclose(fp);

  EXPECT_NE(text.find("extern uint64_t ExportFallback_f(void);"),
    std::string::npos) << text;
  EXPECT_NE(text.find("extern uint64_t ExportEarlier_g(void);"),
    std::string::npos) << text;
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

  // Write a 20-byte ELF header for machine to path, enough for ponyc's
  // architecture check. Without elf_class, the class is the usual one for the
  // machine: 32-bit for EM_386 and EM_ARM, and 64-bit for the others.
  bool put_elf_header(const std::string& path, uint16_t machine,
    unsigned char elf_class = ELFCLASSNONE)
  {
    if(elf_class == ELFCLASSNONE)
      elf_class = ((machine == EM_386) || (machine == EM_ARM)) ? ELFCLASS32 :
        ELFCLASS64;

    unsigned char header[20] = {0x7f, 'E', 'L', 'F', elf_class, 1};
    header[18] = (unsigned char)(machine & 0xff);
    header[19] = (unsigned char)(machine >> 8);
    FILE* f = fopen(path.c_str(), "wb");
    if(f == NULL)
      return false;
    size_t written = fwrite(header, 1, sizeof(header), f);
    return (fclose(f) == 0) && (written == sizeof(header));
  }

  // Create an empty file at path.
  bool put_empty_file(const std::string& path)
  {
    int fd = open(path.c_str(), O_CREAT | O_WRONLY, 0644);
    if(fd < 0)
      return false;
    close(fd);
    return true;
  }

  // Create musl's loader for arch, as musl installs it, in base/lib.
  bool put_musl_loader(const std::string& base, const char* arch = "x86_64")
  {
    std::string dir = base + "/lib";
    mkdir_p(dir);
    return put_empty_file(dir + "/ld-musl-" + arch + ".so.1");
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

// target_libc_is_musl returns the target C library. With no explicit triple it
// looks in the sysroot's standard lib directories: glibc ships libc.so.6 there,
// musl ships its loader, ld-musl-<arch>.so.1. A glibc libc.so.6 wins over a
// musl loader, and the result is glibc when neither is there. An explicit
// triple, a musl-named default triple, and a non-Linux target each
// short-circuit that probe.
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
  char both_tmpl[] = "/tmp/ponyc_libc_both_XXXXXX";
  char empty_tmpl[] = "/tmp/ponyc_libc_empty_XXXXXX";
  ASSERT_NE(mkdtemp(glibc_tmpl), nullptr);
  ASSERT_NE(mkdtemp(musl_tmpl), nullptr);
  ASSERT_NE(mkdtemp(split_tmpl), nullptr);
  ASSERT_NE(mkdtemp(both_tmpl), nullptr);
  ASSERT_NE(mkdtemp(empty_tmpl), nullptr);
  std::string glibc_root = glibc_tmpl;
  std::string musl_root = musl_tmpl;
  std::string split_root = split_tmpl;
  std::string both_root = both_tmpl;
  std::string empty_root = empty_tmpl;
  roots.push_back(glibc_root);
  roots.push_back(musl_root);
  roots.push_back(split_root);
  roots.push_back(both_root);
  roots.push_back(empty_root);

  // usr-merged glibc: libc.so.6 in /usr/lib. musl: its loader in /lib. Non-
  // usr-merged glibc: libc.so.6 in /lib, where crt1.o would sit in /usr/lib.
  // Both, as with a musl package on Fedora: glibc's libc.so.6 in /usr/lib64,
  // later in the directory order than musl's loader in /lib.
  ASSERT_TRUE(put_libc_so_6(glibc_root, "/usr/lib"));
  ASSERT_TRUE(put_musl_loader(musl_root));
  ASSERT_TRUE(put_libc_so_6(split_root, "/lib"));
  ASSERT_TRUE(put_libc_so_6(both_root, "/usr/lib64"));
  ASSERT_TRUE(put_musl_loader(both_root));

  // A gnu, non-musl Linux triple so the fingerprint runs. It tests for
  // libc.so.6 by path with no ELF/arch validation, and the musl loader's file
  // name follows the triple's architecture, so a fixed x86-64 triple and
  // put_musl_loader's x86-64 loader keep the test host-independent.
  // opt.triple stays LLVM-owned (see set_triple).
  set_triple(&opt, "x86_64-unknown-linux-gnu");
  opt.user_triple = false;

  // libc.so.6 present in a standard lib dir -> glibc.
  opt.sysroot = const_cast<char*>(glibc_root.c_str());
  ASSERT_FALSE(target_libc_is_musl(&opt));

  // musl's loader and no libc.so.6 -> musl.
  opt.sysroot = const_cast<char*>(musl_root.c_str());
  ASSERT_TRUE(target_libc_is_musl(&opt));

  // Non-usr-merged split (libc.so.6 in /lib, not beside the crt dir) -> glibc.
  opt.sysroot = const_cast<char*>(split_root.c_str());
  ASSERT_FALSE(target_libc_is_musl(&opt));

  // glibc's libc.so.6 and musl's loader -> glibc.
  opt.sysroot = const_cast<char*>(both_root.c_str());
  ASSERT_FALSE(target_libc_is_musl(&opt));

  // Neither -> glibc, as the default triple says.
  opt.sysroot = const_cast<char*>(empty_root.c_str());
  ASSERT_FALSE(target_libc_is_musl(&opt));

  // Only the loader for the target's architecture counts: an aarch64 target
  // with only musl's x86-64 loader -> glibc; with its own loader -> musl.
  set_triple(&opt, "aarch64-unknown-linux-gnu");
  opt.sysroot = const_cast<char*>(musl_root.c_str());
  ASSERT_FALSE(target_libc_is_musl(&opt));
  ASSERT_TRUE(put_musl_loader(musl_root, "aarch64"));
  ASSERT_TRUE(target_libc_is_musl(&opt));
  set_triple(&opt, "x86_64-unknown-linux-gnu");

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
  // default triple names. The root also holds a musl loader, so the result is
  // glibc only if ponyc finds that libc.so.6.
  char i386_tmpl[] = "/tmp/ponyc_libc_i386_XXXXXX";
  ASSERT_NE(mkdtemp(i386_tmpl), nullptr);
  std::string i386_root = i386_tmpl;
  roots.push_back(i386_root);
  ASSERT_TRUE(put_libc_so_6(i386_root, "/usr/lib/i386-linux-gnu"));
  ASSERT_TRUE(put_musl_loader(i386_root, "i386"));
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

  // The standard directories hold neither: the result comes from the Nix C
  // library.
  opt.sysroot = const_cast<char*>(empty_root.c_str());
  ASSERT_FALSE(target_libc_is_musl(&opt));
  ASSERT_EQ(unlink((nix_libc + "/lib/libc.so.6").c_str()), 0);
  ASSERT_FALSE(target_libc_is_musl(&opt));
  ASSERT_TRUE(put_musl_loader(nix_libc));
  ASSERT_TRUE(target_libc_is_musl(&opt));

  // A C library in the --sysroot sets the result, whatever the Nix C library
  // is.
  ASSERT_TRUE(put_libc_so_6(nix_libc, "/lib"));
  opt.sysroot = const_cast<char*>(musl_root.c_str());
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

// Whether a target is a cross target depends on the architecture, the OS and
// the environment of the two triples, with or without a vendor.
TEST_F(CodegenTest, CrossTargetComparesArchitectureOsAndEnvironment)
{
  // The vendor doesn't count, and either triple can leave it out.
  EXPECT_FALSE(is_cross_target("x86_64-linux-musl",
    "x86_64-alpine-linux-musl"));
  EXPECT_FALSE(is_cross_target("x86_64-unknown-linux-musl",
    "x86_64-alpine-linux-musl"));
  EXPECT_FALSE(is_cross_target("x86_64-unknown-linux-musl",
    "x86_64-linux-musl"));
  EXPECT_FALSE(is_cross_target("aarch64-linux-musl",
    "aarch64-alpine-linux-musl"));
  EXPECT_FALSE(is_cross_target("x86_64-linux-gnu", "x86_64-pc-linux-gnu"));
  EXPECT_FALSE(is_cross_target("x86_64-unknown-linux-gnu",
    "x86_64-linux-gnu"));

  // Another environment, architecture or OS is another platform.
  EXPECT_TRUE(is_cross_target("x86_64-unknown-linux-gnu",
    "x86_64-alpine-linux-musl"));
  EXPECT_TRUE(is_cross_target("x86_64-linux-musl",
    "x86_64-unknown-linux-gnu"));
  EXPECT_TRUE(is_cross_target("aarch64-linux-musl",
    "x86_64-alpine-linux-musl"));
  EXPECT_TRUE(is_cross_target("x86_64-unknown-freebsd",
    "x86_64-unknown-openbsd"));
  // Soft float and hard float are two environments, and two spellings of an
  // architecture are one.
  EXPECT_TRUE(is_cross_target("arm-linux-gnueabi",
    "armv7l-unknown-linux-gnueabihf"));
  EXPECT_FALSE(is_cross_target("arm-linux-gnueabihf",
    "armv7l-unknown-linux-gnueabihf"));

  // An OS version or an environment version doesn't count.
  EXPECT_FALSE(is_cross_target("x86_64-unknown-freebsd14.2",
    "x86_64-unknown-freebsd"));
  EXPECT_FALSE(is_cross_target("aarch64-linux-android",
    "aarch64-unknown-linux-android24"));

  // A triple with no environment, or with an environment LLVM has no value
  // for, is a different platform from a gnu or a musl triple.
  EXPECT_TRUE(is_cross_target("x86_64-redhat-linux",
    "x86_64-unknown-linux-gnu"));
  EXPECT_TRUE(is_cross_target("x86_64-unknown-linux-gnu",
    "x86_64-redhat-linux"));
  EXPECT_TRUE(is_cross_target("x86_64-linux", "x86_64-alpine-linux-musl"));
  EXPECT_TRUE(is_cross_target("x86_64-linux-uclibc", "x86_64-linux-gnu"));

  // macOS is one platform under both of its OS names, and another platform
  // than Linux.
  EXPECT_FALSE(is_cross_target("arm64-apple-macosx13.0.0",
    "arm64-apple-darwin23.0.0"));
  EXPECT_TRUE(is_cross_target("x86_64-apple-macosx13.0.0",
    "x86_64-unknown-linux-gnu"));
  EXPECT_TRUE(is_cross_target("x86_64-unknown-linux-gnu",
    "x86_64-apple-darwin23.0.0"));
  EXPECT_FALSE(is_cross_target("arm64-apple-macosx13.0.0",
    "aarch64-apple-darwin23.0.0"));
  EXPECT_TRUE(is_cross_target("arm64-apple-ios17",
    "arm64-apple-darwin23.0.0"));
}

// The host of a build is the triple recorded for ponyc's own runtime for a
// target the user gave, and LLVM's default triple for a default target.
TEST_F(CodegenTest, CrossBuildComparesAUserTripleWithTheOwnRuntime)
{
  // A musl host: the recorded triple names musl, and LLVM's default can name
  // glibc.
  const char* own = "x86_64-unknown-linux-musl";
  const char* llvm = "x86_64-unknown-linux-gnu";

  // The host's own platform from the user is a native build.
  EXPECT_FALSE(is_cross_build("x86_64-linux-musl", true, own, llvm));
  EXPECT_FALSE(is_cross_build("x86_64-alpine-linux-musl", true, own, llvm));

  // The default target is LLVM's default triple, and is a native build.
  EXPECT_FALSE(is_cross_build(llvm, false, own, llvm));

  // A glibc target from the user is a cross build there.
  EXPECT_TRUE(is_cross_build("x86_64-unknown-linux-gnu", true, own, llvm));

  // Another architecture is a cross build with or without a user triple.
  EXPECT_TRUE(is_cross_build("aarch64-linux-musl", true, own, llvm));
  EXPECT_TRUE(is_cross_build("aarch64-unknown-linux-gnu", false, own, llvm));

  // With no recorded triple, the host is LLVM's default triple.
  EXPECT_TRUE(is_cross_build("x86_64-linux-musl", true, NULL, llvm));
  EXPECT_TRUE(is_cross_build("x86_64-linux-musl", true, "", llvm));
  EXPECT_FALSE(is_cross_build("x86_64-linux-gnu", true, NULL, llvm));
  EXPECT_FALSE(is_cross_build("x86_64-linux-gnu", true, "", llvm));
}

// This ponyc's own platform, named by the user, is not a cross target. On a
// musl host where LLVM's default triple names glibc, this fails when the
// host is taken from LLVM's default triple.
TEST_F(CodegenTest, OwnRuntimeTripleFromTheUserIsNotACrossTarget)
{
  const char* own = ponyc_own_runtime_triple();

  if((own == NULL) || (own[0] == '\0'))
    GTEST_SKIP() << "this build records no runtime triple";

  set_triple(&opt, own);
  opt.user_triple = true;
  EXPECT_FALSE(is_cross_compiling(&opt)) << own;
}

// The default target is not a cross target. On a musl host where LLVM's
// default triple names glibc, this fails when the host is always taken from
// the recorded triple.
TEST_F(CodegenTest, DefaultTripleIsNotACrossTarget)
{
  // The fixture's options hold the default target.
  ASSERT_FALSE(opt.user_triple);
  EXPECT_FALSE(is_cross_compiling(&opt)) << opt.triple;
}

// is_cross_build compares a user's target with the recorded triple, so on
// Linux that triple has to name its C library. CMakeLists.txt
// (PONY_RUNTIME_TRIPLE) adds it to a triple that a compiler reports without
// one; a CMAKE_C_COMPILER_TARGET value has to name it itself.
TEST_F(CodegenTest, OwnRuntimeTripleNamesItsEnvironmentOnLinux)
{
  const char* own = ponyc_own_runtime_triple();

  if((own == NULL) || (own[0] == '\0'))
    GTEST_SKIP() << "this build records no runtime triple";

  llvm::Triple triple(llvm::Triple::normalize(own));

  if(!triple.isOSLinux())
    GTEST_SKIP() << own << " is not a Linux triple";

  EXPECT_NE(triple.getEnvironment(), llvm::Triple::UnknownEnvironment) << own;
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

// find_gcc_lib_dir takes the newest GCC built for the target's architecture,
// OS, C library and ABI, but one in the sysroot comes before a newer one
// outside it. It skips a GCC built for another OS or for no OS,
// even a newer one. It takes a GCC for another C library or ABI only when no
// GCC or Nix toolchain matches.
TEST_F(CodegenTest, FindGccLibDirPrefersGccForTarget)
{
  NixVariables variables;

  char tmpl[] = "/tmp/ponyc_gcc_os_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string root = tmpl;
  struct Cleanup
  {
    pass_opt_t* opt;
    std::string dir;
    ~Cleanup()
    {
      opt->sysroot = NULL;
      remove_tree(dir);
    }
  } cleanup{&opt, root};

  auto put_libgcc = [](const std::string& dir)
  {
    mkdir_p(dir);
    int fd = open((dir + "/libgcc.a").c_str(), O_CREAT | O_WRONLY, 0644);
    if(fd >= 0)
      close(fd);
    return fd >= 0;
  };

  // <sysroot>/../lib/gcc holds x86-64 GCCs for several OSes, C libraries and
  // ABIs. Their versions are higher than any real GCC's, so a GCC on the host
  // never wins. They sit in their own directory, out of reach of the other
  // cases' <sysroot>/../../lib/gcc.
  std::string shared = root + "/shared";
  std::string sysroot = shared + "/sysroot";
  std::string gcc = sysroot + "/../lib/gcc/";
  const char* dirs[] = {
    "x86_64-unknown-freebsd14.1/10000",
    "x86_64-linux-gnu/10001",
    "x86_64-pc-linux-gnu/10002",
    "x86_64-redhat-linux/10003",
    "x86_64-alpine-linux-musl/10004",
    "x86_64-none-elf/10005",
    "x86_64-w64-mingw32/10006",
    "x86_64-linux-gnux32/10007",
  };
  mkdir_p(sysroot);
  for(const char* dir : dirs)
    ASSERT_TRUE(put_libgcc(shared + "/lib/gcc/" + dir));

  opt.user_triple = true;

  // FreeBSD: only the FreeBSD GCC counts.
  set_triple(&opt, "x86_64-unknown-freebsd");
  const char* found = find_gcc_lib_dir(sysroot.c_str(), "x86_64-", &opt);
  ASSERT_NE(found, nullptr);
  EXPECT_EQ(std::string(found), gcc + dirs[0]);

  // glibc: the newest glibc GCC, whatever the vendor in its name, and not the
  // newer musl, bare-metal, mingw-w64 or x32 GCC.
  set_triple(&opt, "x86_64-unknown-linux-gnu");
  found = find_gcc_lib_dir(sysroot.c_str(), "x86_64-", &opt);
  ASSERT_NE(found, nullptr);
  EXPECT_EQ(std::string(found), gcc + dirs[3]);

  // A GCC in the target's root filesystem, under <sysroot>/usr/lib/gcc or
  // <sysroot>/usr/lib64/gcc.
  std::string rootfs = root + "/rootfs";
  std::string rootfs_gcc = rootfs + "/usr/lib/gcc/x86_64-linux-gnu/10008";
  ASSERT_TRUE(put_libgcc(rootfs_gcc));
  found = find_gcc_lib_dir(rootfs.c_str(), "x86_64-", &opt);
  ASSERT_NE(found, nullptr);
  EXPECT_EQ(std::string(found), rootfs_gcc);

  std::string rootfs64 = root + "/rootfs64";
  std::string rootfs64_gcc =
    rootfs64 + "/usr/lib64/gcc/x86_64-suse-linux/10009";
  ASSERT_TRUE(put_libgcc(rootfs64_gcc));
  found = find_gcc_lib_dir(rootfs64.c_str(), "x86_64-", &opt);
  ASSERT_NE(found, nullptr);
  EXPECT_EQ(std::string(found), rootfs64_gcc);

  // The GCC in the root filesystem comes before a newer one outside it, such as
  // the host's.
  for(const char* dir : {"/usr/lib/gcc", "/usr/lib64/gcc",
    "/usr/local/lib/gcc"})
  {
    std::string own_root = root + "/own" + std::to_string(strlen(dir));
    std::string own_gcc = own_root + "/rootfs" + dir + "/x86_64-linux-gnu/1";
    ASSERT_TRUE(put_libgcc(own_gcc));
    ASSERT_TRUE(put_libgcc(own_root + "/lib/gcc/x86_64-linux-gnu/10010"));
    found = find_gcc_lib_dir((own_root + "/rootfs").c_str(), "x86_64-", &opt);
    ASSERT_NE(found, nullptr) << dir;
    EXPECT_EQ(std::string(found), own_gcc);
  }

  // But one for another C library in the root filesystem doesn't.
  std::string mixed_root = root + "/mixed";
  ASSERT_TRUE(put_libgcc(mixed_root +
    "/rootfs/usr/lib/gcc/x86_64-alpine-linux-musl/10011"));
  ASSERT_TRUE(put_libgcc(mixed_root + "/lib/gcc/x86_64-linux-gnu/10010"));
  found = find_gcc_lib_dir((mixed_root + "/rootfs").c_str(), "x86_64-", &opt);
  ASSERT_NE(found, nullptr);
  EXPECT_EQ(std::string(found),
    mixed_root + "/rootfs/../lib/gcc/x86_64-linux-gnu/10010");

  // Each case takes the GCC for the target's C library, ARM float ABI or x32
  // ABI, even when the other GCC is newer.
  struct AbiCase
  {
    const char* triple;
    const char* arch_prefix;
    const char* right;
    const char* wrong;
  };
  const AbiCase abi_cases[] = {
    {"x86_64-unknown-linux-musl", "x86_64-", "x86_64-alpine-linux-musl",
      "x86_64-linux-gnu"},
    {"x86_64-unknown-linux-gnu", "x86_64-", "x86_64-redhat-linux",
      "x86_64-alpine-linux-musl"},
    {"x86_64-unknown-linux-gnux32", "x86_64-", "x86_64-linux-gnux32",
      "x86_64-linux-gnu"},
    {"x86_64-unknown-linux-gnu", "x86_64-", "x86_64-linux-gnu",
      "x86_64-linux-gnux32"},
    {"armv7-unknown-linux-gnueabihf", "arm-", "arm-linux-gnueabihf",
      "arm-linux-gnueabi"},
    {"armv5te-unknown-linux-gnueabi", "arm-", "arm-linux-gnueabi",
      "arm-linux-gnueabihf"},
    // OpenWrt names a hard-float musl GCC arm-openwrt-linux-muslgnueabi, an
    // environment that gives no float ABI.
    {"armv7-unknown-linux-musleabihf", "arm-", "arm-openwrt-linux-muslgnueabi",
      "arm-linux-gnueabihf"},
  };
  for(const AbiCase& a : abi_cases)
  {
    std::string case_root = root + "/abi-" + a.triple + "-" + a.right;
    std::string case_sysroot = case_root + "/sysroot";
    mkdir_p(case_sysroot);
    ASSERT_TRUE(put_libgcc(case_root + "/lib/gcc/" + a.right + "/10000"));
    ASSERT_TRUE(put_libgcc(case_root + "/lib/gcc/" + a.wrong + "/10001"));
    set_triple(&opt, a.triple);
    found = find_gcc_lib_dir(case_sysroot.c_str(), a.arch_prefix, &opt);
    ASSERT_NE(found, nullptr) << a.triple;
    EXPECT_EQ(std::string(found),
      case_sysroot + "/../lib/gcc/" + a.right + "/10000") << a.triple;
  }

  // With no --triple, the C library comes from the sysroot, not from the
  // default triple, which names glibc on a musl host.
  std::string probe_root = root + "/probe";
  std::string probe_sysroot = probe_root + "/sysroot";
  ASSERT_TRUE(put_musl_loader(probe_sysroot));
  std::string probe_gcc = probe_root + "/lib/gcc/";
  ASSERT_TRUE(put_libgcc(probe_gcc + "x86_64-alpine-linux-musl/10000"));
  ASSERT_TRUE(put_libgcc(probe_gcc + "x86_64-linux-gnu/10001"));
  set_triple(&opt, "x86_64-unknown-linux-gnu");
  opt.user_triple = false;
  opt.sysroot = const_cast<char*>(probe_sysroot.c_str());
  found = find_gcc_lib_dir(probe_sysroot.c_str(), "x86_64-", &opt);
  ASSERT_NE(found, nullptr);
  EXPECT_EQ(std::string(found),
    probe_sysroot + "/../lib/gcc/x86_64-alpine-linux-musl/10000");

  // With no GCC for the target's ABI, the newest GCC for another one, as a
  // sysroot without a GCC of its own still needs libgcc.a. The case assumes
  // the host has no x32 GCC: a host x32 GCC matches the target's ABI and comes
  // before this fallback.
  std::string fallback_root = root + "/fallback";
  std::string fallback_sysroot = fallback_root + "/sysroot";
  mkdir_p(fallback_sysroot);
  ASSERT_TRUE(put_libgcc(fallback_root + "/lib/gcc/x86_64-linux-gnu/10000"));
  set_triple(&opt, "x86_64-unknown-linux-gnux32");
  opt.user_triple = true;
  found = find_gcc_lib_dir(fallback_sysroot.c_str(), "x86_64-", &opt);
  ASSERT_NE(found, nullptr);
  EXPECT_EQ(std::string(found),
    fallback_sysroot + "/../lib/gcc/x86_64-linux-gnu/10000");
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
  // wins. The x86-64 GCC is the newest, and it isn't for the target. Among the
  // 32-bit x86 GCCs, ponyc takes the newest for the target's C library.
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

  for(const char* prefix : {"i386-", "i486-", "i586-", "i686-"})
  {
    set_triple(&opt, "i686-pc-linux-gnu");
    const char* found = find_gcc_lib_dir(sysroot.c_str(), prefix, &opt);
    ASSERT_NE(found, nullptr) << prefix;
    EXPECT_EQ(std::string(found), gcc + dirs[1]) << prefix;

    set_triple(&opt, "i686-pc-linux-musl");
    found = find_gcc_lib_dir(sysroot.c_str(), prefix, &opt);
    ASSERT_NE(found, nullptr) << prefix;
    EXPECT_EQ(std::string(found), gcc + dirs[2]) << prefix;
  }
}

// In a native build, the Nix environment describes the build machine. It isn't
// used when --sysroot names another root filesystem. A cross build with a
// --sysroot still uses a Nix toolchain that builds for the target.
TEST_F(CodegenTest, NixEnvironmentIsUnusedInNativeBuildWithSysroot)
{
  NixVariables variables;

  char tmpl[] = "/tmp/ponyc_nix_sysroot_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string root = tmpl;
  struct Cleanup
  {
    pass_opt_t* opt;
    std::string dir;
    ~Cleanup()
    {
      opt->sysroot = NULL;
      remove_tree(dir);
    }
  } cleanup{&opt, root};

  std::string wrapper = root + "/wrapper";
  mkdir_p(wrapper + "/nix-support");
  ASSERT_EQ(setenv("NIX_CC", wrapper.c_str(), 1), 0);
  ASSERT_EQ(setenv("NIX_LDFLAGS", ("-L" + root).c_str(), 1), 0);

  char* host = LLVMGetDefaultTargetTriple();
  set_triple(&opt, host);
  LLVMDisposeMessage(host);
  opt.user_triple = false;

  nixenv_t nix;
  EXPECT_TRUE(links_build_machine_libs(&opt));
  EXPECT_TRUE(nixenv_probe_target(&opt, &nix));
  EXPECT_EQ(nix.lib_dir_count, 1u);

  opt.sysroot = const_cast<char*>("");
  EXPECT_TRUE(links_build_machine_libs(&opt));

  // On macOS, --sysroot names an SDK.
  opt.sysroot = const_cast<char*>(root.c_str());
  bool sdk = target_is_macosx(opt.triple);
  EXPECT_EQ(sdk, links_build_machine_libs(&opt));
  EXPECT_EQ(sdk, nixenv_probe_target(&opt, &nix));
  EXPECT_EQ(sdk ? 1u : 0u, nix.lib_dir_count);

  std::string gnu = cross_linux_triple("gnu");
  std::string loader = std::string("/nix/store/y-glibc/lib/")
    + ((gnu.compare(0, 7, "aarch64") == 0)
      ? "ld-linux-aarch64.so.1" : "ld-linux-x86-64.so.2");
  ASSERT_TRUE(set_nix_loader(wrapper, loader.c_str()));
  set_triple(&opt, gnu.c_str());
  opt.user_triple = true;
  EXPECT_FALSE(links_build_machine_libs(&opt));
  EXPECT_TRUE(nixenv_probe_target(&opt, &nix));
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

  // A Nix toolchain for the target comes before a newer GCC for another C
  // library.
  std::string musl_gcc = root + "/lib/gcc/" + arch_prefix + "linux-musl/10000";
  mkdir_p(musl_gcc);
  ASSERT_TRUE(put_empty_file(musl_gcc + "/libgcc.a"));
  found = find_gcc_lib_dir(sysroot.c_str(), arch_prefix.c_str(), &opt);
  ASSERT_NE(found, nullptr);
  EXPECT_EQ(libdir, found);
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

  ASSERT_TRUE(put_elf_header(libdir + "/crt1.o",
    (arch == "aarch64") ? EM_AARCH64 : EM_X86_64));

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

  // The same machine in a 32-bit ELF file is another architecture.
  uint16_t machine = (arch == "aarch64") ? EM_AARCH64 : EM_X86_64;
  ASSERT_TRUE(put_elf_header(libdir + "/crt1.o", machine, ELFCLASS32));
  EXPECT_EQ(find_cross_toolchain_sysroot(&opt, errors), nullptr);
  EXPECT_EQ(errors_get_count(errors), 1u);
  ASSERT_TRUE(put_elf_header(libdir + "/crt1.o", machine));
  errors_free(opt.check.errors);
  opt.check.errors = errors_alloc();
  errors = opt.check.errors;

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


namespace
{
  // Write a libponyrt.bc stand-in, an empty module built for triple with the
  // program's data layout, to dir.
  bool put_runtime_stand_in(const std::string& dir, const std::string& triple,
    compile_t* c)
  {
    mkdir_p(dir);
    LLVMContextRef context = LLVMContextCreate();
    LLVMModuleRef module = LLVMModuleCreateWithNameInContext("rt", context);
    LLVMSetTarget(module, triple.c_str());
    LLVMSetDataLayout(module, LLVMGetDataLayoutStr(c->module));
    bool written =
      LLVMWriteBitcodeToFile(module, (dir + "/libponyrt.bc").c_str()) == 0;
    LLVMDisposeModule(module);
    LLVMContextDispose(context);
    return written;
  }

  // Saves opt's search paths, triple, sysroot and user_triple, clears the
  // search paths, and restores all four on every exit path.
  struct MergeOptions
  {
    pass_opt_t* opt;
    strlist_t* paths;
    char* sysroot;
    bool user_triple;
    std::string triple;

    explicit MergeOptions(pass_opt_t* o)
      : opt(o), paths(o->module_search_paths), sysroot(o->sysroot),
        user_triple(o->user_triple), triple(o->triple)
    {
      opt->module_search_paths = NULL;
    }

    void add_path(const std::string& dir)
    {
      opt->module_search_paths = strlist_append(opt->module_search_paths,
        stringtab(opt->strtab, dir.c_str()));
    }

    ~MergeOptions()
    {
      strlist_free(opt->module_search_paths);
      opt->module_search_paths = paths;
      opt->sysroot = sysroot;
      opt->user_triple = user_triple;
      LLVMDisposeMessage(opt->triple);
      opt->triple = LLVMCreateMessage(triple.c_str());
    }
  };
}

namespace
{
  // Sets c's program lib paths and opt's own runtime directories for a test.
  // On every exit path it clears c's lib paths and merge state and restores
  // opt's. The arrays stay owned here, so codegen_cleanup never frees them.
  struct RuntimeDirs
  {
    compile_t* c;
    pass_opt_t* opt;
    std::vector<std::string> dirs;
    std::vector<const char*> ptrs;
    strlist_t* own;

    RuntimeDirs(compile_t* comp, pass_opt_t* o)
      : c(comp), opt(o), own(o->own_runtime_paths)
    {
      opt->own_runtime_paths = NULL;
    }

    void set(const std::vector<std::string>& d)
    {
      dirs = d;
      ptrs.clear();
      for(const std::string& dir : dirs)
        ptrs.push_back(stringtab(opt->strtab, dir.c_str()));
      c->lib_paths = ptrs.data();
      c->lib_path_count = ptrs.size();
    }

    void set_own(const std::string& dir)
    {
      opt->own_runtime_paths = strlist_append(opt->own_runtime_paths,
        stringtab(opt->strtab, dir.c_str()));
    }

    ~RuntimeDirs()
    {
      c->lib_paths = NULL;
      c->lib_path_count = 0;
      c->runtime_bitcode_merged = false;
      c->merged_runtime_dir = NULL;
      strlist_free(opt->own_runtime_paths);
      opt->own_runtime_paths = own;
    }
  };

  // Restores opt->lib_search_paths, which a test replaces, on every exit.
  struct RestoreLibPaths
  {
    pass_opt_t* opt;
    strlist_t* saved;

    explicit RestoreLibPaths(pass_opt_t* o)
      : opt(o), saved(o->lib_search_paths)
    {}

    void set(const std::string& dir)
    {
      if(opt->lib_search_paths != saved)
        strlist_free(opt->lib_search_paths);

      opt->lib_search_paths = strlist_append(NULL,
        stringtab(opt->strtab, dir.c_str()));
    }

    ~RestoreLibPaths()
    {
      if(opt->lib_search_paths != saved)
        strlist_free(opt->lib_search_paths);

      opt->lib_search_paths = saved;
    }
  };

  // A runtime directory: dir with the archive name (if not empty), crt objects
  // for machine (if not 0), and a libponyrt.bc for bc_triple (if not empty).
  // elf_class is the class of the crt objects, for a machine that has both.
  bool put_runtime_dir(compile_t* c, const std::string& dir,
    const char* archive, uint16_t machine, const std::string& bc_triple,
    unsigned char elf_class = ELFCLASSNONE)
  {
    mkdir_p(dir);
    if((archive[0] != '\0') && !put_empty_file(dir + "/" + archive))
      return false;
    if((machine != 0) &&
      (!put_elf_header(dir + "/crtbeginS.o", machine, elf_class) ||
      !put_elf_header(dir + "/crtbeginT.o", machine, elf_class)))
      return false;
    if(!bc_triple.empty() && !put_runtime_stand_in(dir, bc_triple, c))
      return false;
    return true;
  }

  // triple with its C library swapped between glibc and musl, keeping its
  // ARM float ABI and x86-64 ABI.
  std::string other_libc(const std::string& triple)
  {
    llvm::Triple t(llvm::Triple::normalize(triple));
    llvm::Triple::EnvironmentType env;

    switch(t.getEnvironment())
    {
      case llvm::Triple::Musl: env = llvm::Triple::GNU; break;
      case llvm::Triple::MuslEABI: env = llvm::Triple::GNUEABI; break;
      case llvm::Triple::MuslEABIHF: env = llvm::Triple::GNUEABIHF; break;
      case llvm::Triple::MuslX32: env = llvm::Triple::GNUX32; break;
      case llvm::Triple::GNUEABI: env = llvm::Triple::MuslEABI; break;
      case llvm::Triple::GNUEABIHF: env = llvm::Triple::MuslEABIHF; break;
      case llvm::Triple::GNUX32: env = llvm::Triple::MuslX32; break;
      default: env = llvm::Triple::Musl; break;
    }

    t.setEnvironment(env);
    return t.str();
  }

  // The ELF machine for a triple's architecture, or 0 for one the tests don't
  // cover.
  uint16_t machine_of(const std::string& triple)
  {
    std::string arch = triple.substr(0, triple.find('-'));
    if(arch == "x86_64") return EM_X86_64;
    if(arch == "aarch64") return EM_AARCH64;
    if((arch.size() == 4) && (arch[0] == 'i') && (arch.substr(2) == "86"))
      return EM_386;
    if(arch.compare(0, 3, "arm") == 0) return EM_ARM;
    if(arch == "riscv64") return EM_RISCV;
    return 0;
  }

  // The last error's message and the messages of its frames, one per line.
  std::string last_error(pass_opt_t* opt)
  {
    errormsg_t* e = errors_get_first(opt->check.errors);
    if(e == NULL)
      return "";
    while(e->next != NULL)
      e = e->next;
    std::string text = e->msg;
    for(errormsg_t* f = e->frame; f != NULL; f = f->frame)
      text += std::string("\n") + f->msg;
    return text;
  }
}


// ponyc's own directory and its lib/<PONY_ARCH> directories hold its own
// runtime whatever --link-arch says. A lib directory for another link arch
// doesn't.
TEST_F(CodegenTest, InstalledLibDirsHoldTheOwnRuntime)
{
  TEST_COMPILE("actor Main\n  new create(env: Env) => None");

  std::string own_triple = ponyc_own_runtime_triple() == NULL ? ""
    : ponyc_own_runtime_triple();
  uint16_t machine = machine_of(own_triple);
  if((machine == 0) || (own_triple.find("-linux") == std::string::npos))
    GTEST_SKIP() << "own runtime triple '" << own_triple << "' not covered";

  std::string other = other_libc(own_triple);

  char tmpl[] = "/tmp/ponyc_own_lib_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string root = tmpl;
  MergeOptions options(&opt);
  RuntimeDirs dirs(compile, &opt);
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{root};
  struct RestoreLinkArch
  {
    pass_opt_t* opt;
    char* saved;
    ~RestoreLinkArch() { opt->link_arch = saved; }
  } restore{&opt, opt.link_arch};

  std::string bin = root + "/bin";
  std::string own_lib = root + "/lib/" PONY_ARCH;
  std::string bin_lib = bin + "/lib/" PONY_ARCH;
  std::string other_lib = root + "/lib/other";
  ASSERT_TRUE(put_runtime_dir(compile, bin, "libponyrt-pic.a", machine, ""));
  ASSERT_TRUE(put_runtime_dir(compile, bin_lib, "libponyrt-pic.a", machine,
    ""));
  ASSERT_TRUE(put_runtime_dir(compile, own_lib, "libponyrt-pic.a", machine,
    ""));
  ASSERT_TRUE(put_runtime_dir(compile, other_lib, "libponyrt-pic.a",
    machine, ""));
  opt.user_triple = true;
  opt.pic = true;
  opt.staticbin = false;
  set_triple(&opt, other.c_str());

  // With another --link-arch, bin and lib/<PONY_ARCH> are still ponyc's own,
  // so ponyc takes the runtime from lib/other.
  char other_arch[] = "other";
  opt.link_arch = other_arch;
  ASSERT_TRUE(module_init_lib(&opt, (bin + "/").c_str()));
  dirs.set({bin, own_lib, bin_lib, other_lib});
  const char* crt = NULL;
  const char* archive = NULL;
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_NE(archive, nullptr);
  EXPECT_EQ(std::string(archive), other_lib + "/libponyrt-pic.a");

  // Without lib/other, ponyc reports an error naming its own directories.
  dirs.set({bin, own_lib, bin_lib});
  size_t before = errors_get_count(opt.check.errors);
  EXPECT_FALSE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_EQ(errors_get_count(opt.check.errors), before + 1);
  std::string msg = last_error(&opt);
  EXPECT_NE(msg.find(bin + " (built for " + own_triple + ": another C "
    "library)"), std::string::npos) << msg;
  EXPECT_NE(msg.find(own_lib + " (built for " + own_triple + ": another C "
    "library)"), std::string::npos) << msg;
  EXPECT_NE(msg.find(bin_lib + " (built for " + own_triple + ": another C "
    "library)"), std::string::npos) << msg;
}

// For a target ponyc's own runtime isn't built for, ponyc skips its own
// directory and takes the runtime and crt objects from the next one; for its
// own target it keeps its own directory.
TEST_F(CodegenTest, StaticRuntimeSkipsOwnRuntimeForAnotherTarget)
{
  TEST_COMPILE("actor Main\n  new create(env: Env) => None");

  std::string own_triple = ponyc_own_runtime_triple() == NULL ? ""
    : ponyc_own_runtime_triple();
  uint16_t machine = machine_of(own_triple);
  if((machine == 0) || (own_triple.find("-linux") == std::string::npos))
    GTEST_SKIP() << "own runtime triple '" << own_triple << "' not covered";

  std::string other = other_libc(own_triple);

  char tmpl[] = "/tmp/ponyc_static_own_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string root = tmpl;
  MergeOptions options(&opt);
  RuntimeDirs dirs(compile, &opt);
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{root};

  std::string own = root + "/own";
  std::string user = root + "/user";
  ASSERT_TRUE(put_runtime_dir(compile, own, "libponyrt-pic.a", machine, ""));
  ASSERT_TRUE(put_runtime_dir(compile, user, "libponyrt-pic.a", machine, ""));
  dirs.set({own, user});
  // A symlinked spelling of ponyc's own directory still counts as its own.
  ASSERT_EQ(symlink(own.c_str(), (root + "/own-link").c_str()), 0);
  dirs.set_own(root + "/own-link");
  opt.user_triple = true;
  opt.pic = true;
  opt.staticbin = false;

  const char* crt = NULL;
  const char* archive = NULL;
  set_triple(&opt, other.c_str());
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_NE(crt, nullptr);
  ASSERT_NE(archive, nullptr);
  EXPECT_EQ(std::string(crt), user);
  EXPECT_EQ(std::string(archive), user + "/libponyrt-pic.a");

  set_triple(&opt, own_triple.c_str());
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_NE(crt, nullptr);
  ASSERT_NE(archive, nullptr);
  EXPECT_EQ(std::string(crt), own);
  EXPECT_EQ(std::string(archive), own + "/libponyrt-pic.a");

  // In ponyc's own directory, the triple the build recorded describes the
  // static runtime, not a libponyrt.bc left from another build.
  std::string own_stale = root + "/own-stale";
  ASSERT_TRUE(put_runtime_dir(compile, own_stale, "libponyrt-pic.a", machine,
    other));
  dirs.set_own(own_stale);
  dirs.set({own_stale, user});
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_NE(archive, nullptr);
  EXPECT_EQ(std::string(archive), own_stale + "/libponyrt-pic.a");

  // ponyc's own runtime for its own target, without crt objects of its own:
  // the link finds it by name and takes crt objects from a later directory.
  std::string crt_only = root + "/crt-only";
  std::string own_bare = root + "/own-bare";
  ASSERT_TRUE(put_runtime_dir(compile, own_bare, "libponyrt-pic.a", 0, ""));
  ASSERT_TRUE(put_runtime_dir(compile, crt_only, "", machine, ""));
  dirs.set_own(own_bare);
  dirs.set({own_bare, crt_only});
  archive = "unset";
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_NE(crt, nullptr);
  EXPECT_EQ(std::string(crt), crt_only);
  EXPECT_EQ(archive, nullptr);

  // For another target, past ponyc's own runtime: ponyc links a runtime built
  // for that target that has no crt objects of its own, and takes crt objects
  // from ponyc's own directory, which differs from the target in its C
  // library only.
  std::string served = root + "/served";
  ASSERT_TRUE(put_runtime_dir(compile, served, "libponyrt-pic.a", 0,
    other));
  dirs.set({own, served});
  set_triple(&opt, other.c_str());
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_NE(archive, nullptr);
  EXPECT_EQ(std::string(archive), served + "/libponyrt-pic.a");
  ASSERT_NE(crt, nullptr);
  EXPECT_EQ(std::string(crt), own);
  set_triple(&opt, own_triple.c_str());

  // Only ponyc's own runtime, for another target: an error naming it, but
  // not a directory with crt objects alone.
  std::string arm_crt = root + "/arm-crt";
  ASSERT_TRUE(put_runtime_dir(compile, arm_crt, "", EM_AARCH64, ""));
  dirs.set({own, arm_crt});
  set_triple(&opt, other.c_str());
  size_t before = errors_get_count(opt.check.errors);
  EXPECT_FALSE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_EQ(errors_get_count(opt.check.errors), before + 1);
  std::string msg = last_error(&opt);
  EXPECT_NE(msg.find("could not find a Pony runtime for " + other),
    std::string::npos) << msg;
  EXPECT_NE(msg.find(", with its crt objects, and add its directory"),
    std::string::npos) << msg;
  EXPECT_EQ(msg.find(arm_crt), std::string::npos) << msg;
  EXPECT_NE(msg.find(own + " (built for " + own_triple + ": another C "
    "library)"), std::string::npos) << msg;
}

// A directory whose libponyrt.bc is for another target never supplies the
// static runtime, even with an archive and crt objects for the target's ELF
// machine; neither does a directory nothing is known about whose crt objects
// are for another ELF machine.
TEST_F(CodegenTest, StaticRuntimeSkipsDirectoriesForAnotherTarget)
{
  TEST_COMPILE("actor Main\n  new create(env: Env) => None");

  char tmpl[] = "/tmp/ponyc_static_bc_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string root = tmpl;
  MergeOptions options(&opt);
  RuntimeDirs dirs(compile, &opt);
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{root};

  std::string glibc = root + "/glibc";
  std::string aarch64 = root + "/aarch64";
  std::string good = root + "/good";
  ASSERT_TRUE(put_runtime_dir(compile, glibc, "libponyrt-pic.a", EM_X86_64,
    "x86_64-unknown-linux-gnu"));
  ASSERT_TRUE(put_runtime_dir(compile, aarch64, "libponyrt-pic.a",
    EM_AARCH64, ""));
  ASSERT_TRUE(put_runtime_dir(compile, good, "libponyrt-pic.a", EM_X86_64, ""));
  dirs.set({glibc, aarch64, good});
  opt.user_triple = true;
  opt.pic = true;
  opt.staticbin = false;
  set_triple(&opt, "x86_64-unknown-linux-musl");

  const char* crt = NULL;
  const char* archive = NULL;
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_NE(archive, nullptr);
  EXPECT_EQ(std::string(archive), good + "/libponyrt-pic.a");
  ASSERT_NE(crt, nullptr);
  EXPECT_EQ(std::string(crt), good);

  // Without the good directory, ponyc's default is the glibc runtime and no
  // other directory can replace it: an error.
  dirs.set({glibc, aarch64});
  size_t before = errors_get_count(opt.check.errors);
  EXPECT_FALSE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_EQ(errors_get_count(opt.check.errors), before + 1);
  std::string msg = last_error(&opt);
  EXPECT_NE(msg.find(glibc + " (built for x86_64-unknown-linux-gnu: another "
    "C library)"), std::string::npos) << msg;

  // Past the glibc runtime, a directory with the runtime but no crt objects
  // isn't taken by path; a later one with crt objects is.
  std::string bare = root + "/bare";
  ASSERT_TRUE(put_runtime_dir(compile, bare, "libponyrt-pic.a", 0, ""));
  dirs.set({glibc, bare, good});
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_NE(archive, nullptr);
  EXPECT_EQ(std::string(archive), good + "/libponyrt-pic.a");
  dirs.set({glibc, bare});
  before = errors_get_count(opt.check.errors);
  EXPECT_FALSE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_EQ(errors_get_count(opt.check.errors), before + 1);
  msg = last_error(&opt);
  EXPECT_NE(msg.find(bare + " (no crtbeginS.o for the target's architecture)"),
    std::string::npos) << msg;

  // The same two in the other order: the aarch64 directory comes first, and
  // its crt objects are for another ELF machine.
  dirs.set({aarch64, glibc});
  before = errors_get_count(opt.check.errors);
  EXPECT_FALSE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_EQ(errors_get_count(opt.check.errors), before + 1);
  msg = last_error(&opt);
  EXPECT_NE(msg.find(aarch64 + " (crt objects for another architecture)"),
    std::string::npos) << msg;

  // A libponyrt.bc for another architecture, and one that isn't bitcode,
  // which records no target.
  std::string arm_bc = root + "/arm-bc";
  std::string garbage = root + "/garbage";
  ASSERT_TRUE(put_runtime_dir(compile, arm_bc, "libponyrt-pic.a", EM_X86_64,
    "aarch64-unknown-linux-musl"));
  ASSERT_TRUE(put_runtime_dir(compile, garbage, "libponyrt-pic.a",
    EM_X86_64, ""));
  FILE* f = fopen((garbage + "/libponyrt.bc").c_str(), "w");
  ASSERT_NE(f, nullptr);
  fputs("not bitcode", f);
  fclose(f);
  dirs.set({arm_bc});
  before = errors_get_count(opt.check.errors);
  EXPECT_FALSE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_EQ(errors_get_count(opt.check.errors), before + 1);
  msg = last_error(&opt);
  EXPECT_NE(msg.find(arm_bc + " (built for aarch64-unknown-linux-musl: "
    "another architecture or OS)"), std::string::npos) << msg;
  dirs.set({arm_bc, garbage});
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_NE(archive, nullptr);
  EXPECT_EQ(std::string(archive), garbage + "/libponyrt-pic.a");

  // A crt object that isn't ELF records no architecture: ponyc
  // doesn't take that directory's runtime by path, but may link it by name.
  std::string junk = root + "/junk";
  ASSERT_TRUE(put_runtime_dir(compile, junk, "libponyrt-pic.a", 0, ""));
  f = fopen((junk + "/crtbeginS.o").c_str(), "w");
  ASSERT_NE(f, nullptr);
  fputs("not ELF", f);
  fclose(f);
  dirs.set({junk, good});
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_NE(archive, nullptr);
  EXPECT_EQ(std::string(archive), good + "/libponyrt-pic.a");
  std::string crt_only = root + "/crt-only";
  ASSERT_TRUE(put_runtime_dir(compile, crt_only, "", EM_X86_64, ""));
  dirs.set({junk, crt_only});
  archive = "unset";
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  EXPECT_EQ(archive, nullptr);
  ASSERT_NE(crt, nullptr);
  EXPECT_EQ(std::string(crt), crt_only);
}

// Two targets can have the same ELF machine and differ in the ELF class. The
// crt objects of one aren't for the other.
TEST_F(CodegenTest, StaticRuntimeSkipsDirectoriesForAnotherElfClass)
{
  TEST_COMPILE("actor Main\n  new create(env: Env) => None");

  char tmpl[] = "/tmp/ponyc_static_class_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string root = tmpl;
  MergeOptions options(&opt);
  RuntimeDirs dirs(compile, &opt);
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{root};

  struct target_t
  {
    const char* triple;
    uint16_t machine;
    unsigned char elf_class;
  };

  const target_t targets[] = {
    {"x86_64-unknown-linux-gnu", EM_X86_64, ELFCLASS64},
    {"x86_64-unknown-linux-gnux32", EM_X86_64, ELFCLASS32},
    {"x86_64-unknown-linux-muslx32", EM_X86_64, ELFCLASS32},
    {"aarch64-unknown-linux-gnu", EM_AARCH64, ELFCLASS64},
    {"aarch64-unknown-linux-gnu_ilp32", EM_AARCH64, ELFCLASS32},
    {"riscv64-unknown-linux-gnu", EM_RISCV, ELFCLASS64},
    {"riscv32-unknown-linux-gnu", EM_RISCV, ELFCLASS32}
  };

  opt.user_triple = true;
  opt.pic = true;
  opt.staticbin = false;

  for(const target_t& target : targets)
  {
    SCOPED_TRACE(target.triple);
    std::string other = root + "/" + target.triple + "/other";
    std::string good = root + "/" + target.triple + "/good";
    unsigned char other_class =
      (target.elf_class == ELFCLASS64) ? ELFCLASS32 : ELFCLASS64;
    ASSERT_TRUE(put_runtime_dir(compile, other, "libponyrt-pic.a",
      target.machine, "", other_class));
    ASSERT_TRUE(put_runtime_dir(compile, good, "libponyrt-pic.a",
      target.machine, "", target.elf_class));
    set_triple(&opt, target.triple);

    const char* crt = NULL;
    const char* archive = NULL;
    dirs.set({other, good});
    ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
    ASSERT_NE(archive, nullptr);
    EXPECT_EQ(std::string(archive), good + "/libponyrt-pic.a");
    ASSERT_NE(crt, nullptr);
    EXPECT_EQ(std::string(crt), good);

    dirs.set({other});
    size_t before = errors_get_count(opt.check.errors);
    EXPECT_FALSE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
    ASSERT_EQ(errors_get_count(opt.check.errors), before + 1);
    std::string msg = last_error(&opt);
    EXPECT_NE(msg.find(other + " (crt objects for another architecture)"),
      std::string::npos) << msg;
  }
}

// On Linux ponyc takes the runtime by full path from the first program lib
// path with crt objects for the target, when that path holds the runtime.
// Otherwise it links the runtime by name, unless the first directory on -L
// that holds it is known to be built for another target.
TEST_F(CodegenTest, StaticRuntimeByPathOrByName)
{
  TEST_COMPILE("actor Main\n  new create(env: Env) => None");

  char tmpl[] = "/tmp/ponyc_static_name_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string root = tmpl;
  MergeOptions options(&opt);
  RuntimeDirs dirs(compile, &opt);
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{root};

  // A directory with only a libponyrt.bc for another target holds no archive
  // that -l could find.
  std::string crt_only = root + "/crt";
  std::string bc_only = root + "/bc-only";
  ASSERT_TRUE(put_runtime_dir(compile, crt_only, "", EM_X86_64, ""));
  ASSERT_TRUE(put_runtime_dir(compile, bc_only, "", 0,
    "x86_64-unknown-linux-musl"));
  dirs.set({bc_only, crt_only});
  opt.user_triple = true;
  opt.pic = true;
  opt.staticbin = true;
  set_triple(&opt, "x86_64-unknown-linux-gnu");

  const char* crt = NULL;
  const char* archive = "unset";
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  EXPECT_EQ(archive, nullptr);
  ASSERT_NE(crt, nullptr);
  EXPECT_EQ(std::string(crt), crt_only);

  // A --lib-path directory, first on -L, whose archive is for another
  // target: -l would link it, so ponyc reports an error. If that directory
  // holds only libponyrt.a, which a PIC link doesn't use, -l is safe.
  std::string lib_path = root + "/lib-path";
  ASSERT_TRUE(put_runtime_dir(compile, lib_path, "libponyrt.a", 0,
    "x86_64-unknown-linux-musl"));
  RestoreLibPaths lib_paths(&opt);
  lib_paths.set(lib_path);

  size_t before = errors_get_count(opt.check.errors);
  EXPECT_FALSE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_EQ(errors_get_count(opt.check.errors), before + 1);
  std::string msg = last_error(&opt);
  EXPECT_NE(msg.find(lib_path + " (built for x86_64-unknown-linux-musl: "
    "another C library)"), std::string::npos) << msg;
  EXPECT_NE(msg.find(bc_only + " (built for x86_64-unknown-linux-musl: "
    "another C library)"), std::string::npos) << msg;

  opt.staticbin = false;
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  EXPECT_EQ(archive, nullptr);

  // A --lib-path directory whose runtime records no target comes first on
  // -L, ahead of a program lib path built for another target: the link finds
  // the first by name.
  std::string unknown = root + "/unknown";
  std::string musl = root + "/musl";
  ASSERT_TRUE(put_runtime_dir(compile, unknown, "libponyrt-pic.a", 0, ""));
  ASSERT_TRUE(put_runtime_dir(compile, musl, "libponyrt-pic.a", 0,
    "x86_64-unknown-linux-musl"));
  lib_paths.set(unknown);
  dirs.set({crt_only, musl});
  archive = "unset";
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  EXPECT_EQ(archive, nullptr);
  ASSERT_NE(crt, nullptr);
  EXPECT_EQ(std::string(crt), crt_only);

  // A program lib path with the runtime and crt objects for the target wins
  // over an earlier one with the runtime alone, and over --lib-path.
  std::string complete = root + "/complete";
  ASSERT_TRUE(put_runtime_dir(compile, complete, "libponyrt-pic.a",
    EM_X86_64, ""));
  dirs.set({unknown, complete});
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_NE(archive, nullptr);
  EXPECT_EQ(std::string(archive), complete + "/libponyrt-pic.a");
  ASSERT_NE(crt, nullptr);
  EXPECT_EQ(std::string(crt), complete);

  // The first program lib path with crt objects has no archive: the link
  // finds the archive by name, in the earlier directory.
  std::string archive_only = root + "/archive-only";
  ASSERT_TRUE(put_runtime_dir(compile, archive_only, "libponyrt-pic.a", 0,
    ""));
  lib_paths.set(root + "/none");
  dirs.set({archive_only, crt_only, complete});
  archive = "unset";
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  EXPECT_EQ(archive, nullptr);
  ASSERT_NE(crt, nullptr);
  EXPECT_EQ(std::string(crt), crt_only);

  // A sysroot directory on -L holds the runtime ahead of a program lib path
  // built for another target: the link finds the sysroot's by name.
  std::string sysroot_lib = root + "/sysroot-lib";
  ASSERT_TRUE(put_runtime_dir(compile, sysroot_lib, "libponyrt-pic.a", 0,
    ""));
  const char* system_dirs[] = {stringtab(opt.strtab, sysroot_lib.c_str())};
  dirs.set({musl, crt_only});
  ASSERT_TRUE(select_runtime_link_inputs(compile, system_dirs, 1, &crt,
    &archive));
  EXPECT_EQ(archive, nullptr);
  EXPECT_FALSE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));

  // Past a program lib path built for another target, ponyc looks at the
  // program lib paths, not --lib-path, for one it can link by path.
  std::string bad_full = root + "/bad-full";
  std::string lib_full = root + "/lib-full";
  ASSERT_TRUE(put_runtime_dir(compile, bad_full, "libponyrt-pic.a", EM_X86_64,
    "x86_64-unknown-linux-musl"));
  ASSERT_TRUE(put_runtime_dir(compile, lib_full, "libponyrt-pic.a", EM_X86_64,
    ""));
  lib_paths.set(lib_full);
  dirs.set({bad_full, complete});
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_NE(archive, nullptr);
  EXPECT_EQ(std::string(archive), complete + "/libponyrt-pic.a");

  // Even a complete runtime on --lib-path comes after the program lib paths.
  std::string lib_complete = root + "/lib-complete";
  ASSERT_TRUE(put_runtime_dir(compile, lib_complete, "libponyrt-pic.a",
    EM_X86_64, ""));
  lib_paths.set(lib_complete);
  dirs.set({complete});
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_NE(archive, nullptr);
  EXPECT_EQ(std::string(archive), complete + "/libponyrt-pic.a");
}

// A --static link needs crtbeginT.o; a directory with only crtbeginS.o doesn't
// supply it.
TEST_F(CodegenTest, StaticLinkNeedsCrtbeginT)
{
  TEST_COMPILE("actor Main\n  new create(env: Env) => None");

  char tmpl[] = "/tmp/ponyc_static_t_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string root = tmpl;
  MergeOptions options(&opt);
  RuntimeDirs dirs(compile, &opt);
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{root};

  std::string s_only = root + "/s-only";
  ASSERT_TRUE(put_runtime_dir(compile, s_only, "libponyrt.a", EM_X86_64, ""));
  ASSERT_EQ(unlink((s_only + "/crtbeginT.o").c_str()), 0);
  dirs.set({s_only});
  opt.user_triple = true;
  opt.pic = true;
  opt.staticbin = true;
  set_triple(&opt, "x86_64-unknown-linux-gnu");

  const char* crt = NULL;
  const char* archive = NULL;
  size_t before = errors_get_count(opt.check.errors);
  EXPECT_FALSE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_EQ(errors_get_count(opt.check.errors), before + 1);
  std::string msg = last_error(&opt);
  EXPECT_NE(msg.find("could not find crt objects (crtbeginT.o) for "
    "x86_64-unknown-linux-gnu"), std::string::npos) << msg;
}

// At the default verbosity, ponyc prints each directory it skips once and the
// one it takes the runtime from.
TEST_F(CodegenTest, StaticRuntimeVerboseOutput)
{
  TEST_COMPILE("actor Main\n  new create(env: Env) => None");

  char tmpl[] = "/tmp/ponyc_static_v_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string root = tmpl;
  MergeOptions options(&opt);
  RuntimeDirs dirs(compile, &opt);
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{root};

  // The x32 runtime is skipped, and so are its crt objects, which ponyc looks
  // at because the good directory has none of its own.
  std::string x32 = root + "/x32";
  std::string good = root + "/good";
  std::string crt_only = root + "/crt-only";
  ASSERT_TRUE(put_runtime_dir(compile, x32, "libponyrt-pic.a", EM_X86_64,
    "x86_64-unknown-linux-gnux32"));
  ASSERT_TRUE(put_runtime_dir(compile, good, "libponyrt-pic.a", 0,
    "x86_64-unknown-linux-gnu"));
  ASSERT_TRUE(put_runtime_dir(compile, crt_only, "", EM_X86_64, ""));
  dirs.set({x32, good, crt_only});
  opt.user_triple = true;
  opt.pic = true;
  opt.staticbin = false;
  opt.verbosity = VERBOSITY_INFO;
  set_triple(&opt, "x86_64-unknown-linux-gnu");

  const char* crt = NULL;
  const char* archive = NULL;
  testing::internal::CaptureStderr();
  bool ok = select_runtime_link_inputs(compile, NULL, 0, &crt, &archive);
  std::string out = testing::internal::GetCapturedStderr();
  ASSERT_TRUE(ok);

  std::string skip = "Skipping " + x32 + ": built for "
    "x86_64-unknown-linux-gnux32 (the other x86-64 ABI, x32 or 64-bit)\n";
  size_t first = out.find(skip);
  EXPECT_NE(first, std::string::npos) << out;
  EXPECT_EQ(out.rfind(skip), first) << out;
  EXPECT_NE(out.find("Using the Pony runtime in " + good + "\n"),
    std::string::npos) << out;

  // The link would find a runtime with crt objects for another architecture
  // by name; ponyc skips it and takes a complete one by path.
  std::string arm = root + "/arm";
  std::string complete = root + "/complete";
  ASSERT_TRUE(put_runtime_dir(compile, arm, "libponyrt-pic.a", EM_AARCH64,
    ""));
  ASSERT_TRUE(put_runtime_dir(compile, complete, "libponyrt-pic.a",
    EM_X86_64, ""));
  dirs.set({arm, crt_only, complete});
  testing::internal::CaptureStderr();
  ok = select_runtime_link_inputs(compile, NULL, 0, &crt, &archive);
  out = testing::internal::GetCapturedStderr();
  ASSERT_TRUE(ok) << out;
  EXPECT_NE(out.find("Skipping " + arm +
    ": crt objects for another architecture\n"), std::string::npos) << out;
  EXPECT_NE(out.find("Using the Pony runtime in " + complete + "\n"),
    std::string::npos) << out;

  // A runtime that records no target, which the link finds by name.
  std::string bare = root + "/bare";
  ASSERT_TRUE(put_runtime_dir(compile, bare, "libponyrt-pic.a", 0, ""));
  dirs.set({bare, crt_only});
  archive = "unset";
  testing::internal::CaptureStderr();
  ok = select_runtime_link_inputs(compile, NULL, 0, &crt, &archive);
  out = testing::internal::GetCapturedStderr();
  ASSERT_TRUE(ok) << out;
  EXPECT_EQ(archive, nullptr);
  EXPECT_NE(out.find("Using the Pony runtime in " + bare + "\n"),
    std::string::npos) << out;

  // A runtime with no crt objects anywhere: an error, and no line saying
  // ponyc uses that runtime.
  dirs.set({good});
  testing::internal::CaptureStderr();
  ok = select_runtime_link_inputs(compile, NULL, 0, &crt, &archive);
  out = testing::internal::GetCapturedStderr();
  EXPECT_FALSE(ok);
  EXPECT_EQ(out.find("Using the Pony runtime"), std::string::npos) << out;
  dirs.set({bare, crt_only});

  // Below the default verbosity, ponyc prints nothing.
  opt.verbosity = VERBOSITY_MINIMAL;
  testing::internal::CaptureStderr();
  ok = select_runtime_link_inputs(compile, NULL, 0, &crt, &archive);
  out = testing::internal::GetCapturedStderr();
  EXPECT_TRUE(ok);
  EXPECT_EQ(out, "");
}

// For a merged runtime, ponyc takes crt objects from the runtime's directory,
// else from one built for the target or for another C library only; never
// from one built for another ABI.
TEST_F(CodegenTest, MergedRuntimeCrtObjects)
{
  TEST_COMPILE("actor Main\n  new create(env: Env) => None");

  char tmpl[] = "/tmp/ponyc_merged_crt_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string root = tmpl;
  MergeOptions options(&opt);
  RuntimeDirs dirs(compile, &opt);
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{root};

  std::string bc_only = root + "/bc-only";
  std::string x32 = root + "/x32";
  std::string glibc = root + "/glibc";
  ASSERT_TRUE(put_runtime_dir(compile, bc_only, "", 0,
    "x86_64-unknown-linux-musl"));
  ASSERT_TRUE(put_runtime_dir(compile, x32, "libponyrt-pic.a", EM_X86_64,
    "x86_64-unknown-linux-gnux32"));
  ASSERT_TRUE(put_runtime_dir(compile, glibc, "libponyrt-pic.a", EM_X86_64,
    "x86_64-unknown-linux-gnu"));
  opt.user_triple = true;
  opt.pic = true;
  opt.staticbin = false;
  set_triple(&opt, "x86_64-unknown-linux-musl");
  compile->runtime_bitcode_merged = true;
  compile->merged_runtime_dir = stringtab(opt.strtab, bc_only.c_str());

  const char* crt = NULL;
  const char* archive = "unset";
  dirs.set({bc_only, x32, glibc});
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_NE(crt, nullptr);
  EXPECT_EQ(std::string(crt), glibc);
  EXPECT_EQ(archive, nullptr);

  // The merged runtime's directory comes first when it has crt objects for
  // the target, and not when they're for another ELF machine.
  std::string merged_crt = root + "/merged-crt";
  std::string merged_arm = root + "/merged-arm";
  ASSERT_TRUE(put_runtime_dir(compile, merged_crt, "", EM_X86_64,
    "x86_64-unknown-linux-musl"));
  ASSERT_TRUE(put_runtime_dir(compile, merged_arm, "", EM_AARCH64,
    "x86_64-unknown-linux-musl"));
  dirs.set({glibc, merged_crt});
  compile->merged_runtime_dir = stringtab(opt.strtab, merged_crt.c_str());
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_NE(crt, nullptr);
  EXPECT_EQ(std::string(crt), merged_crt);
  dirs.set({glibc, merged_arm});
  compile->merged_runtime_dir = stringtab(opt.strtab, merged_arm.c_str());
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_NE(crt, nullptr);
  EXPECT_EQ(std::string(crt), glibc);
  compile->merged_runtime_dir = stringtab(opt.strtab, bc_only.c_str());

  dirs.set({bc_only, x32});
  size_t before = errors_get_count(opt.check.errors);
  EXPECT_FALSE(select_runtime_link_inputs(compile, NULL, 0, &crt, &archive));
  ASSERT_EQ(errors_get_count(opt.check.errors), before + 1);
  std::string msg = last_error(&opt);
  EXPECT_NE(msg.find("could not find crt objects (crtbeginS.o) for "
    "x86_64-unknown-linux-musl"), std::string::npos) << msg;
  EXPECT_NE(msg.find(x32 + " (built for x86_64-unknown-linux-gnux32: the "
    "other x86-64 ABI, x32 or 64-bit)"), std::string::npos) << msg;
}

// On the BSDs the link finds libponyrt.a by name, unless the first directory
// that holds it is known to be built for another target; then ponyc links the
// first one that isn't by full path.
TEST_F(CodegenTest, BsdStaticRuntime)
{
  TEST_COMPILE("actor Main\n  new create(env: Env) => None");

  char tmpl[] = "/tmp/ponyc_static_bsd_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string root = tmpl;
  MergeOptions options(&opt);
  RuntimeDirs dirs(compile, &opt);
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{root};

  std::string linux_rt = root + "/linux";
  std::string freebsd_rt = root + "/freebsd";
  ASSERT_TRUE(put_runtime_dir(compile, linux_rt, "libponyrt.a", 0,
    "x86_64-unknown-linux-gnu"));
  ASSERT_TRUE(put_runtime_dir(compile, freebsd_rt, "libponyrt.a", 0, ""));
  dirs.set({linux_rt, freebsd_rt});
  opt.user_triple = true;
  opt.pic = true;
  opt.staticbin = false;
  set_triple(&opt, "x86_64-unknown-freebsd15.0");

  const char* archive = NULL;
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, NULL, &archive));
  ASSERT_NE(archive, nullptr);
  EXPECT_EQ(std::string(archive), freebsd_rt + "/libponyrt.a");

  // A runtime in a --lib-path directory comes first, and the link finds it
  // by name.
  std::string lib_path = root + "/lib-path";
  ASSERT_TRUE(put_runtime_dir(compile, lib_path, "libponyrt.a", 0, ""));
  RestoreLibPaths lib_paths(&opt);
  lib_paths.set(lib_path);
  archive = "unset";
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, NULL, &archive));
  EXPECT_EQ(archive, nullptr);

  // On the BSDs ponyc ignores crt objects in a runtime directory, because the
  // link takes them from the system: the link finds that runtime by name.
  std::string arm_crt = root + "/arm-crt";
  ASSERT_TRUE(put_runtime_dir(compile, arm_crt, "libponyrt.a", EM_AARCH64,
    ""));
  lib_paths.set(arm_crt);
  archive = "unset";
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, NULL, &archive));
  EXPECT_EQ(archive, nullptr);

  // Only the Linux runtime, on --lib-path and as a program lib path:
  // -lponyrt would link it, so an error that names it once.
  lib_paths.set(linux_rt);
  dirs.set({linux_rt});
  size_t before = errors_get_count(opt.check.errors);
  EXPECT_FALSE(select_runtime_link_inputs(compile, NULL, 0, NULL, &archive));
  ASSERT_EQ(errors_get_count(opt.check.errors), before + 1);
  std::string msg = last_error(&opt);
  std::string line = linux_rt + " (built for x86_64-unknown-linux-gnu: "
    "another architecture or OS)";
  size_t first = msg.find(line);
  EXPECT_NE(first, std::string::npos) << msg;
  EXPECT_EQ(msg.rfind(line), first) << msg;
  EXPECT_NE(msg.find("for this target, and add its directory"),
    std::string::npos) << msg;

  // No runtime anywhere: link it by name.
  std::string empty = root + "/empty";
  mkdir_p(empty);
  lib_paths.set(empty);
  dirs.set({empty});
  archive = "unset";
  ASSERT_TRUE(select_runtime_link_inputs(compile, NULL, 0, NULL, &archive));
  EXPECT_EQ(archive, nullptr);

  // The first holder on -L is built for another target; a later system
  // directory holds the FreeBSD runtime, which ponyc links by full path.
  lib_paths.set(linux_rt);
  const char* system_dirs[] = {stringtab(opt.strtab, freebsd_rt.c_str())};
  ASSERT_TRUE(select_runtime_link_inputs(compile, system_dirs, 1, NULL,
    &archive));
  ASSERT_NE(archive, nullptr);
  EXPECT_EQ(std::string(archive), freebsd_rt + "/libponyrt.a");
}

// A near-miss libponyrt.bc doesn't stop the build when a program lib path
// holds a static runtime ponyc can link for the target.
TEST_F(CodegenTest, MergeFallsBackToAStaticRuntime)
{
  TEST_COMPILE("actor Main\n  new create(env: Env) => None");

  char tmpl[] = "/tmp/ponyc_merge_static_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string root = tmpl;
  MergeOptions options(&opt);
  RuntimeDirs dirs(compile, &opt);
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{root};

  std::string gnu = root + "/gnu";
  std::string musl = root + "/musl";
  ASSERT_TRUE(put_runtime_dir(compile, gnu, "libponyrt-pic.a", EM_X86_64,
    "x86_64-unknown-linux-gnu"));
  ASSERT_TRUE(put_runtime_dir(compile, musl, "libponyrt-pic.a", EM_X86_64, ""));
  options.add_path(gnu);
  options.add_path(musl);
  opt.user_triple = true;
  opt.pic = true;
  opt.staticbin = false;
  set_triple(&opt, "x86_64-unknown-linux-musl");

  size_t before = errors_get_count(opt.check.errors);

  dirs.set({gnu, musl});
  EXPECT_TRUE(codegen_merge_runtime_bitcode(compile));
  EXPECT_FALSE(compile->runtime_bitcode_merged);
  EXPECT_EQ(errors_get_count(opt.check.errors), before);

  dirs.set({gnu});
  EXPECT_FALSE(codegen_merge_runtime_bitcode(compile));
  ASSERT_EQ(errors_get_count(opt.check.errors), before + 1);
  std::string msg = last_error(&opt);
  EXPECT_NE(msg.find("no Pony runtime for x86_64-unknown-linux-musl: ponyc "
    "can't use any libponyrt.bc it found for this architecture and OS, or any "
    "static runtime."), std::string::npos) << msg;
  EXPECT_NE(msg.find(gnu + "/libponyrt.bc (built for "
    "x86_64-unknown-linux-gnu: another C library)"), std::string::npos)
    << msg;

  // A static runtime that records no target, which the link would find by
  // name: the merge falls back to it.
  std::string bare = root + "/bare";
  std::string crt_only = root + "/crt-only";
  ASSERT_TRUE(put_runtime_dir(compile, bare, "libponyrt-pic.a", 0, ""));
  ASSERT_TRUE(put_runtime_dir(compile, crt_only, "", EM_X86_64, ""));
  dirs.set({bare, crt_only});
  before = errors_get_count(opt.check.errors);
  EXPECT_TRUE(codegen_merge_runtime_bitcode(compile));
  EXPECT_EQ(errors_get_count(opt.check.errors), before);

  // No archive in any directory ponyc knows of: the link would look for one
  // in the linker's other directories, which ponyc can't check, so the
  // near-miss error stands.
  dirs.set({crt_only});
  EXPECT_FALSE(codegen_merge_runtime_bitcode(compile));
  ASSERT_EQ(errors_get_count(opt.check.errors), before + 1);
  before = errors_get_count(opt.check.errors);

  // A static runtime whose only crt objects are for another x86-64 ABI: the
  // error lists the directory refused for crt objects.
  std::string x32 = root + "/x32";
  ASSERT_TRUE(put_runtime_dir(compile, x32, "", EM_X86_64,
    "x86_64-unknown-linux-gnux32"));
  dirs.set({bare, x32});
  EXPECT_FALSE(codegen_merge_runtime_bitcode(compile));
  ASSERT_EQ(errors_get_count(opt.check.errors), before + 1);
  msg = last_error(&opt);
  EXPECT_NE(msg.find(x32 + " (crt objects built for "
    "x86_64-unknown-linux-gnux32: the other x86-64 ABI, x32 or 64-bit)"),
    std::string::npos) << msg;
  before = errors_get_count(opt.check.errors);

  // Only an archive with crt objects for another architecture: the error
  // lists that directory too.
  std::string arm = root + "/arm";
  ASSERT_TRUE(put_runtime_dir(compile, arm, "libponyrt-pic.a", EM_AARCH64,
    ""));
  dirs.set({arm});
  EXPECT_FALSE(codegen_merge_runtime_bitcode(compile));
  ASSERT_EQ(errors_get_count(opt.check.errors), before + 1);
  msg = last_error(&opt);
  EXPECT_NE(msg.find(arm + " (crt objects for another architecture)"),
    std::string::npos) << msg;
}

// ponyc merges the first runtime on the search path that matches the target,
// skipping near misses before it, and records the directory it came from.
TEST_F(CodegenTest, MergeRecordsTheMergedRuntimesDirectory)
{
  TEST_COMPILE("actor Main\n  new create(env: Env) => None");

  char tmpl[] = "/tmp/ponyc_merge_dir_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string root = tmpl;
  MergeOptions options(&opt);
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{root};

  // The program's own triple, with the C library from the triple.
  opt.user_triple = true;
  std::string triple = opt.triple;
  std::string near_triple = other_libc(triple);

  std::string empty = root + "/empty";
  std::string near = root + "/near";
  std::string match = root + "/match";
  std::string later = root + "/later";
  mkdir_p(empty);
  ASSERT_TRUE(put_runtime_stand_in(near, near_triple, compile));
  ASSERT_TRUE(put_runtime_stand_in(match, triple, compile));
  ASSERT_TRUE(put_runtime_stand_in(later, triple, compile));
  options.add_path(empty);
  options.add_path(near);
  options.add_path(match);
  options.add_path(later);

  size_t errors_before = errors_get_count(opt.check.errors);
  ASSERT_TRUE(codegen_merge_runtime_bitcode(compile));
  EXPECT_EQ(errors_get_count(opt.check.errors), errors_before);
  EXPECT_TRUE(compile->runtime_bitcode_merged);
  ASSERT_NE(compile->merged_runtime_dir, nullptr);
  EXPECT_EQ(std::string(compile->merged_runtime_dir), match);
}

// With no --triple, a sysroot that holds musl's loader makes the target musl,
// so ponyc reports an error for a glibc runtime instead of merging it.
TEST_F(CodegenTest, MergeReportsGlibcRuntimeForMuslSysroot)
{
  TEST_COMPILE("actor Main\n  new create(env: Env) => None");

  NixVariables variables;
  char tmpl[] = "/tmp/ponyc_merge_musl_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string root = tmpl;
  MergeOptions options(&opt);
  struct Cleanup
  {
    std::string dir;
    ~Cleanup() { remove_tree(dir); }
  } cleanup{root};

  std::string sysroot = root + "/sysroot";
  std::string gnu = root + "/gnu";
  ASSERT_TRUE(put_musl_loader(sysroot));
  ASSERT_TRUE(put_runtime_stand_in(gnu, "x86_64-unknown-linux-gnu", compile));
  options.add_path(gnu);

  set_triple(&opt, "x86_64-unknown-linux-gnu");
  opt.user_triple = false;
  opt.sysroot = const_cast<char*>(sysroot.c_str());

  errors_t* errors = opt.check.errors;
  size_t errors_before = errors_get_count(errors);
  ASSERT_FALSE(codegen_merge_runtime_bitcode(compile));
  EXPECT_FALSE(compile->runtime_bitcode_merged);
  EXPECT_EQ(compile->merged_runtime_dir, nullptr);
  ASSERT_EQ(errors_get_count(errors), errors_before + 1);

  errormsg_t* e = errors_get_first(errors);
  for(size_t i = 0; i < errors_before; i++)
    e = e->next;

  std::string msg = e->msg;
  EXPECT_NE(msg.find("x86_64-unknown-linux-gnu (musl C library)"),
    std::string::npos) << msg;
  ASSERT_NE(e->frame, nullptr);
  std::string line = e->frame->msg;
  EXPECT_NE(line.find(gnu + "/libponyrt.bc (built for "
    "x86_64-unknown-linux-gnu: another C library)"), std::string::npos)
    << line;
}

// On Alpine, gcompat installs a libc.so.6 that links to libgcompat.so.0, a
// glibc shim over musl, and older Alpine releases link it to musl's loader.
// That host's C library is still musl.
TEST_F(CodegenTest, TargetLibcMuslSeesThroughGcompat)
{
  NixVariables variables;
  char tmpl[] = "/tmp/ponyc_gcompat_XXXXXX";
  ASSERT_NE(mkdtemp(tmpl), nullptr);
  std::string root = tmpl;
  struct Cleanup
  {
    pass_opt_t* opt;
    std::string dir;
    ~Cleanup()
    {
      opt->sysroot = NULL;
      remove_tree(dir);
    }
  } cleanup{&opt, root};

  std::string lib = root + "/lib";
  std::string libc_so_6 = lib + "/libc.so.6";
  ASSERT_TRUE(put_musl_loader(root));
  ASSERT_TRUE(put_empty_file(lib + "/libgcompat.so.0"));

  set_triple(&opt, "x86_64-unknown-linux-gnu");
  opt.user_triple = false;
  opt.sysroot = const_cast<char*>(root.c_str());

  ASSERT_EQ(symlink("libgcompat.so.0", libc_so_6.c_str()), 0);
  EXPECT_TRUE(target_libc_is_musl(&opt));

  ASSERT_EQ(unlink(libc_so_6.c_str()), 0);
  ASSERT_EQ(symlink("ld-musl-x86_64.so.1", libc_so_6.c_str()), 0);
  EXPECT_TRUE(target_libc_is_musl(&opt));

  // A real libc.so.6 is glibc, and so is a link to a versioned glibc file,
  // as glibc before 2.34 installs it.
  ASSERT_EQ(unlink(libc_so_6.c_str()), 0);
  ASSERT_TRUE(put_empty_file(lib + "/libc-2.31.so"));
  ASSERT_EQ(symlink("libc-2.31.so", libc_so_6.c_str()), 0);
  EXPECT_FALSE(target_libc_is_musl(&opt));

  ASSERT_EQ(unlink(libc_so_6.c_str()), 0);
  ASSERT_TRUE(put_empty_file(libc_so_6));
  EXPECT_FALSE(target_libc_is_musl(&opt));
}

#endif

#ifdef PLATFORM_IS_POSIX_BASED
// The triple the ponyc build recorded for its own runtime matches the default
// target.
TEST_F(CodegenTest, OwnRuntimeTripleMatchesTheDefaultTarget)
{
  // The fixture's options hold ponyc's default target and CPU.
  const char* own = ponyc_own_runtime_triple();
  ASSERT_NE(own, nullptr);
  ASSERT_FALSE(opt.user_triple);

  EXPECT_EQ(RUNTIME_MATCH, target_runtime_match(own, opt.triple, opt.cpu,
    target_libc_is_musl(&opt))) << own << " vs " << opt.triple;
}
#endif

// A runtime bitcode triple, a program's target triple, CPU and C library, and
// how the runtime relates to that program.
struct RuntimeTargetCase
{
  const char* runtime;
  const char* target;
  const char* cpu;
  bool target_is_musl;
  runtime_match_t match;
};

TEST(RuntimeBitcodeTargetTest, MergesOnlyACompatibleRuntime)
{
  const runtime_match_t MATCH = RUNTIME_MATCH;
  const runtime_match_t LIBC = RUNTIME_OTHER_LIBC;
  const runtime_match_t FLOAT = RUNTIME_OTHER_FLOAT_ABI;
  const runtime_match_t X32 = RUNTIME_OTHER_X32;
  const runtime_match_t ARM = RUNTIME_NEWER_ARM;
  const runtime_match_t MISMATCH = RUNTIME_MISMATCH;

  const RuntimeTargetCase cases[] =
  {
    // macOS: the same or a newer target version, in either spelling.
    {"arm64-apple-macosx13.0.0", "arm64-apple-macosx13.0.0", "", false, MATCH},
    {"arm64-apple-macosx13.0.0", "arm64-apple-macosx14.0.0", "", false, MATCH},
    {"arm64-apple-macosx13.0.0", "arm64-apple-darwin22.0.0", "", false, MATCH},
    {"aarch64-apple-macosx13.0.0", "arm64-apple-macosx13.0.0", "", false,
      MATCH},
    // A runtime for a newer macOS than the target is a mismatch.
    {"arm64-apple-macosx13.0.0", "arm64-apple-macosx12.0.0", "", false,
      MISMATCH},
    {"arm64-apple-macosx27.0.0", "arm64-apple-macosx13.0.0", "", false,
      MISMATCH},
    {"arm64-apple-macosx13.0.0", "arm64-apple-darwin21.0.0", "", false,
      MISMATCH},
    {"arm64-apple-macosx13.1.0", "arm64-apple-macosx13.0.0", "", false,
      MISMATCH},
    {"arm64-apple-darwin22.0.0", "arm64-apple-macosx13.0.0", "", false, MATCH},
    // Versions are only compared when both triples state one.
    {"arm64-apple-macosx13.0.0", "arm64-apple-macosx", "", false, MATCH},
    {"arm64-apple-macosx13.0.0", "arm64-apple-darwin", "", false, MATCH},
    // ARM and Thumb are one architecture.
    {"thumbv7-unknown-linux-gnueabihf", "armv7-unknown-linux-gnueabihf", "",
      false, MATCH},
    {"thumbebv7-unknown-linux-gnueabihf", "armebv7-unknown-linux-gnueabihf",
      "", false, MATCH},
    // The vendor and, outside macOS, the OS version don't matter.
    {"x86_64-unknown-linux-gnu", "x86_64-pc-linux-gnu", "", false, MATCH},
    {"x86_64-unknown-freebsd14.0", "x86_64-unknown-freebsd15.0", "", false,
      MATCH},
    // A triple in short form matches its normalized form.
    {"aarch64-unknown-linux-gnu", "aarch64-linux-gnu", "", false, MATCH},
    // On Linux the C library comes from target_is_musl, not the target
    // triple, which names glibc on a musl host.
    {"x86_64-unknown-linux-musl", "x86_64-unknown-linux-gnu", "", true, MATCH},
    {"x86_64-alpine-linux-musl", "x86_64-unknown-linux-musl", "", true, MATCH},
    {"x86_64-unknown-linux-gnu", "x86_64-unknown-linux-musl", "", true, LIBC},
    {"x86_64-unknown-linux-musl", "x86_64-unknown-linux-gnu", "", false, LIBC},
    // The ARM float ABI and the x32 ABI must match.
    {"armv7-unknown-linux-gnueabi", "armv7-unknown-linux-gnueabihf", "",
      false, FLOAT},
    {"armv7-unknown-linux-gnueabihf", "armv7-unknown-linux-gnueabi", "",
      false, FLOAT},
    {"x86_64-unknown-linux-gnux32", "x86_64-unknown-linux-gnu", "", false,
      X32},
    // A runtime triple whose environment gives no float ABI is soft-float.
    {"armv7-unknown-linux-musl", "armv7-unknown-linux-gnueabihf", "", true,
      FLOAT},
    // The C library is checked first, then the float ABI, then the ARM tier.
    {"armv7-unknown-linux-gnueabi", "armv7-unknown-linux-gnueabihf", "", true,
      LIBC},
    {"armv7-unknown-linux-gnueabihf", "armv5te-unknown-linux-gnueabi", "",
      false, FLOAT},
    // A target whose environment gives no float ABI is soft-float.
    {"armv7-unknown-linux-musleabihf", "armv7-unknown-linux-musl", "", true,
      FLOAT},
    {"x86_64-unknown-linux-gnux32", "x86_64-unknown-linux-musl", "", true,
      LIBC},
    // ARM: a runtime for the program's architecture tier or an older one
    // matches; one for a newer tier doesn't. v6 and later are one tier, as
    // the runtime's C code tests only ARMV5 and ARMV6. The CPU, when it names
    // an architecture, sets the program's tier.
    {"armv5te-unknown-linux-gnueabi", "armv7-unknown-linux-gnueabi", "",
      false, MATCH},
    {"armv8a-unknown-linux-gnueabihf", "armv7l-unknown-linux-gnueabihf",
      "cortex-a72", false, MATCH},
    {"armv7-unknown-linux-gnueabihf", "armv6-unknown-linux-gnueabihf", "",
      false, MATCH},
    {"armv8a-unknown-linux-gnueabihf", "armv6-unknown-linux-gnueabihf",
      "arm1176jzf-s", false, MATCH},
    {"armv7-unknown-linux-gnueabi", "armv5te-unknown-linux-gnueabi",
      "cortex-a7", false, MATCH},
    {"armv6-unknown-linux-gnueabi", "armv5te-unknown-linux-gnueabi", "",
      false, ARM},
    {"armv7-unknown-linux-gnueabi", "armv7-unknown-linux-gnueabi",
      "arm926ej-s", false, ARM},
    {"thumbv7-unknown-linux-gnueabi", "armv5te-unknown-linux-gnueabi", "",
      false, ARM},
    // A CPU that names no architecture, such as "generic", leaves the
    // triple's tier.
    {"armv6-unknown-linux-gnueabi", "armv5te-unknown-linux-gnueabi",
      "generic", false, ARM},
    // uname's spellings with a trailing "l" give their version.
    {"armv6-unknown-linux-gnueabi", "armv5tel-unknown-linux-gnueabi", "",
      false, ARM},
    {"armv6l-unknown-linux-gnueabi", "armv5te-unknown-linux-gnueabi", "",
      false, ARM},
    // A bare "arm" names no version, so the tier isn't checked.
    {"arm-unknown-linux-gnueabi", "armv5te-unknown-linux-gnueabi", "", false,
      MATCH},
    {"armv7-unknown-linux-gnueabi", "arm-unknown-linux-gnueabi", "", false,
      MATCH},
    // The C library is compared on ARM too.
    {"armv7l-unknown-linux-musleabihf", "armv7l-unknown-linux-gnueabihf", "",
      true, MATCH},
    {"armv7l-unknown-linux-gnueabihf", "armv7l-unknown-linux-gnueabihf", "",
      true, LIBC},
    // x32 must match in both directions.
    {"x86_64-unknown-linux-gnu", "x86_64-unknown-linux-gnux32", "", false,
      X32},
    {"x86_64-unknown-linux-gnux32", "x86_64-unknown-linux-gnux32", "", false,
      MATCH},
    {"x86_64-unknown-linux-muslx32", "x86_64-unknown-linux-gnux32", "", true,
      MATCH},
    // Another architecture or OS is a mismatch, whatever the C library or
    // ABI, so a cross build skips the build machine's runtime.
    {"x86_64-unknown-linux-gnu", "aarch64-unknown-linux-musl", "", true,
      MISMATCH},
    {"x86_64-unknown-linux-musl", "aarch64-unknown-linux-gnu", "", false,
      MISMATCH},
    {"aarch64-unknown-linux-gnu", "armv6-unknown-linux-gnueabi",
      "arm1176jzf-s", false, MISMATCH},
    // The architecture and the OS must match.
    {"arm64-apple-macosx13.0.0", "x86_64-apple-macosx13.0.0", "", false,
      MISMATCH},
    {"arm64-apple-macosx13.0.0", "aarch64-unknown-linux-gnu", "", false,
      MISMATCH},
    {"aarch64-unknown-linux-gnu", "arm64-apple-macosx13.0.0", "", false,
      MISMATCH},
    {"arm64-apple-macosx13.0.0", "arm64-apple-ios16.0.0", "", false, MISMATCH},
    {"x86_64-unknown-linux-gnu", "riscv64-unknown-linux-gnu", "", false,
      MISMATCH},
    {"x86_64-unknown-linux-gnu", "x86_64-unknown-freebsd", "", false, MISMATCH},
    {"x86_64-unknown-linux-musl", "x86_64-unknown-freebsd", "", false,
      MISMATCH},
    // Bitcode without a triple doesn't match a program's target.
    {"", "x86_64-unknown-linux-gnu", "", false, MISMATCH},
  };

  for(const RuntimeTargetCase& c : cases)
  {
    EXPECT_EQ(c.match, target_runtime_match(c.runtime, c.target, c.cpu,
      c.target_is_musl))
      << c.runtime << " into " << c.target << " on CPU '" << c.cpu
      << "', musl " << c.target_is_musl;
  }
}

// Each near miss has its own reason for the error; a mismatch and a match have
// none.
TEST(RuntimeBitcodeTargetTest, NearMissesHaveDistinctReasons)
{
  const runtime_match_t near_misses[] = {RUNTIME_OTHER_LIBC,
    RUNTIME_OTHER_FLOAT_ABI, RUNTIME_OTHER_X32, RUNTIME_NEWER_ARM};
  std::vector<std::string> reasons;

  for(runtime_match_t near_miss : near_misses)
  {
    const char* reason = runtime_match_reason(near_miss);
    ASSERT_NE(reason, nullptr) << near_miss;
    for(const std::string& other : reasons)
      EXPECT_NE(other, reason);
    reasons.push_back(reason);
  }

  EXPECT_EQ(runtime_match_reason(RUNTIME_MISMATCH), nullptr);
  EXPECT_EQ(runtime_match_reason(RUNTIME_MATCH), nullptr);
}

// target_libc_is_musl reads an explicit --triple on every host, Windows
// included.
TEST_F(CodegenTest, TargetLibcMuslFollowsExplicitTriple)
{
  struct LibcCase
  {
    const char* triple;
    bool is_musl;
  };

  const LibcCase cases[] = {
    {"x86_64-unknown-linux-musl", true},
    {"armv7-unknown-linux-musleabihf", true},
    {"x86_64-unknown-linux-gnu", false},
    {"x86_64-unknown-freebsd", false},
  };

  opt.user_triple = true;
  for(const LibcCase& c : cases)
  {
    LLVMDisposeMessage(opt.triple);
    opt.triple = LLVMCreateMessage(c.triple);
    EXPECT_EQ(c.is_musl, target_libc_is_musl(&opt)) << c.triple;
  }
}

TEST_F(CodegenTest, MatchTuplePartialPrefixMatchNeverLifetimesAndOmitsBody)
{
  const char* src =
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
    "    end";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);

  auto* direct_fn = find_defined_function_with_prefix(*module,
    "Main$box__direct");
  ASSERT_NE(direct_fn, nullptr);
  const auto* direct_a = find_entry_alloca(*direct_fn, "a");
  ASSERT_NE(direct_a, nullptr);
  EXPECT_EQ(find_entry_alloca(*direct_fn, "s"), nullptr);
  auto direct_audit = audit_alloca_lifetime(*direct_fn, direct_a);
  EXPECT_EQ(direct_audit.start_count, 1u);
  EXPECT_EQ(direct_audit.end_count, 1u);
  EXPECT_FALSE(direct_audit.access_while_dead);
  EXPECT_FALSE(direct_audit.start_while_alive);
  EXPECT_FALSE(direct_audit.end_while_dead);

  auto* nested_fn = find_defined_function_with_prefix(*module,
    "Main$box__nested");
  ASSERT_NE(nested_fn, nullptr);
  const auto* nested_a = find_entry_alloca(*nested_fn, "a");
  const auto* nested_b = find_entry_alloca(*nested_fn, "b");
  ASSERT_NE(nested_a, nullptr);
  ASSERT_NE(nested_b, nullptr);
  EXPECT_EQ(find_entry_alloca(*nested_fn, "s"), nullptr);
  auto nested_a_audit = audit_alloca_lifetime(*nested_fn, nested_a);
  EXPECT_EQ(nested_a_audit.start_count, 2u);
  EXPECT_EQ(nested_a_audit.end_count, 1u);
  EXPECT_FALSE(nested_a_audit.access_while_dead);
  EXPECT_FALSE(nested_a_audit.start_while_alive);
  EXPECT_FALSE(nested_a_audit.end_while_dead);
  auto nested_b_audit = audit_alloca_lifetime(*nested_fn, nested_b);
  EXPECT_EQ(nested_b_audit.start_count, 2u);
  EXPECT_EQ(nested_b_audit.end_count, 1u);
  EXPECT_FALSE(nested_b_audit.access_while_dead);
  EXPECT_FALSE(nested_b_audit.start_while_alive);
  EXPECT_FALSE(nested_b_audit.end_while_dead);
}

TEST_F(CodegenTest, MatchExhaustiveLastCaseMatchNeverEmitsUnreachable)
{
  const char* src =
    "primitive Tag\n"
    "trait ExSrc\n"
    "  fun make(): (Tag, (U32 | String))\n"
    "class ExU32 is ExSrc\n"
    "  fun make(): (Tag, U32) => (Tag, 9)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    _run[ExU32](ExU32)\n"
    "  fun _run[T: ExSrc](src: T): U32 =>\n"
    "    match \\exhaustive\\ src.make()\n"
    "    | (let t: Tag, let u: U32) => u\n"
    "    | (Tag, let s: String) =>\n"
    "      let _ = s\n"
    "      0\n"
    "    end";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Main$box__run");
  ASSERT_NE(fn, nullptr);
  EXPECT_EQ(find_entry_alloca(*fn, "s"), nullptr);

  bool has_unreachable = false;
  for(const auto& bb : *fn)
  {
    if(llvm::isa<llvm::UnreachableInst>(bb.getTerminator()))
      has_unreachable = true;
  }
  EXPECT_TRUE(has_unreachable);
}

TEST_F(CodegenTest, MatchTupleInAnotherLayoutLifetimes)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let u: ((U64 | None), Bool) = (U64(1), true)\n"
    "    _run[((U64 | None), Bool)]((1, u))\n"
    "  fun _run[A: Any val](x: (U32, A)): U32 =>\n"
    "    match x\n"
    "    | (let a: U32, let p: ((U64, Bool) | (None, Bool))) => a\n"
    "    else\n"
    "      0\n"
    "    end";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Main$box__run");
  ASSERT_NE(fn, nullptr);

  // The case can fail after `a` is bound, when `p` doesn't match.
  for(const char* name : {"a", "p"})
  {
    SCOPED_TRACE(name);
    const auto* local = find_entry_alloca(*fn, name);
    ASSERT_NE(local, nullptr);
    auto audit = audit_alloca_lifetime(*fn, local);
    EXPECT_EQ(audit.start_count, 1u);
    EXPECT_EQ(audit.end_count, 1u);
    EXPECT_FALSE(audit.access_while_dead);
    EXPECT_FALSE(audit.start_while_alive);
    EXPECT_FALSE(audit.end_while_dead);
  }
}

TEST_F(CodegenTest, MatchTupleInAnotherLayoutValuePatternLifetimes)
{
  const char* src =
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
    "    end";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Main$box__run");
  ASSERT_NE(fn, nullptr);
  const auto* a = find_entry_alloca(*fn, "a");
  ASSERT_NE(a, nullptr);
  auto audit = audit_alloca_lifetime(*fn, a);
  EXPECT_EQ(audit.start_count, 1u);
  EXPECT_EQ(audit.end_count, 1u);
  EXPECT_FALSE(audit.access_while_dead);
  EXPECT_FALSE(audit.start_while_alive);
  EXPECT_FALSE(audit.end_while_dead);
}

// The send function of actor's behaviour named behaviour, or nullptr if the
// module doesn't define one.
static llvm::Function* behaviour_send(llvm::Module& module, const char* actor,
  const char* behaviour)
{
  std::string prefix = std::string(actor) + "$tag_" + behaviour + "_";

  for(auto& fn : module)
  {
    if(!fn.isDeclaration() && fn.getName().starts_with(prefix) &&
      fn.getName().ends_with("__send"))
      return &fn;
  }

  return nullptr;
}

// Checks that the send of actor's behaviour named behaviour and actor's
// dispatch each call one holder trace function, the same one, and that the
// holder trace function calls pony_traceknown_routed.
static void check_send_and_dispatch_share_holder_trace(llvm::Module& module,
  const char* actor, const char* behaviour)
{
  auto* send = behaviour_send(module, actor, behaviour);
  ASSERT_NE(send, nullptr) << actor;
  std::string dispatch_prefix = std::string(actor) + "$Dispatch";
  auto* dispatch = find_defined_function_with_prefix(module,
    dispatch_prefix.c_str());
  ASSERT_NE(dispatch, nullptr) << actor;

  auto send_holders = holder_traces_called(send);
  auto dispatch_holders = holder_traces_called(dispatch);
  ASSERT_EQ(send_holders.size(), 1u) << actor;
  ASSERT_EQ(dispatch_holders.size(), 1u) << actor;
  EXPECT_EQ(send_holders[0], dispatch_holders[0]) << actor;

  bool routed = false;

  for(auto& bb : *send_holders[0])
  {
    for(auto& inst : bb)
    {
      auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
      routed = routed || ((call != nullptr) &&
        (call->getCalledFunction() != nullptr) &&
        (call->getCalledFunction()->getName() == "pony_traceknown_routed"));
    }
  }

  EXPECT_TRUE(routed) << actor;
}

// Each behaviour takes a union of tuples whose tuple member holds a
// \nosupertype\ class. Its send and its dispatch trace the message with the
// same holder trace function, which calls pony_traceknown_routed.
TEST_F(CodegenTest, TraceNosupertypeInDiscriminatedTupleUnions)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "  var x: U32 = 1\n"
    "trait T\n"
    "class val A is T\n"
    "class val B is T\n"
    "actor RecvNominal\n"
    "  be recv(v: ((U32, Any tag) | (String, (U32, NoSup iso)))) =>\n"
    "    match consume v\n"
    "    | (let s: String, (_, let n: NoSup iso)) =>\n"
    "      let _ = (s, consume n)\n"
    "    end\n"
    "actor RecvUnion\n"
    "  be recv(v: ((U32, Any tag) | ((String | U32), (U32, NoSup iso)))) =>\n"
    "    match consume v\n"
    "    | (let s: String, (_, let n: NoSup iso)) =>\n"
    "      let _ = (s, consume n)\n"
    "    end\n"
    "actor RecvTrait\n"
    "  be recv(v: ((A val, Any tag) | (T val, (U32, NoSup iso)))) =>\n"
    "    match consume v\n"
    "    | (let b: B val, (_, let n: NoSup iso)) =>\n"
    "      let _ = (b, consume n)\n"
    "    end\n"
    "actor RecvNested\n"
    "  be recv(v: (((Any tag, U32), Any tag) |\n"
    "    (((U32, U32), String), (U32, NoSup iso))))\n"
    "  =>\n"
    "    match consume v\n"
    "    | ((_, let s: String), (_, let n: NoSup iso)) =>\n"
    "      let _ = (s, consume n)\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let v1: ((U32, Any tag) | (String, (U32, NoSup iso))) =\n"
    "      (\"a\", (U32(1), recover iso NoSup end))\n"
    "    RecvNominal.recv(consume v1)\n"
    "    let v2: ((U32, Any tag) | ((String | U32), (U32, NoSup iso))) =\n"
    "      (\"b\", (U32(2), recover iso NoSup end))\n"
    "    RecvUnion.recv(consume v2)\n"
    "    let v3: ((A val, Any tag) | (T val, (U32, NoSup iso))) =\n"
    "      (B, (U32(3), recover iso NoSup end))\n"
    "    RecvTrait.recv(consume v3)\n"
    "    let v4: (((Any tag, U32), Any tag) |\n"
    "      (((U32, U32), String), (U32, NoSup iso))) =\n"
    "      (((U32(1), U32(2)), \"c\"), (U32(4), recover iso NoSup end))\n"
    "    RecvNested.recv(consume v4)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  const char* actors[] = {
    "RecvNominal", "RecvUnion", "RecvTrait", "RecvNested"
  };

  for(const char* name : actors)
    check_send_and_dispatch_share_holder_trace(*module, name, "recv");
}

// Each behaviour takes an Any val, or a tuple whose element can hold an inline
// tuple through an empty interface or through a tuple member with a struct
// or an alias. Its send and its dispatch trace the message with the same
// holder trace function, which calls pony_traceknown_routed.
TEST_F(CodegenTest, TraceInlineTupleElementSendAndDispatchShareHolder)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "  var v: U32 = 1\n"
    "struct PairStruct\n"
    "  var n: U32 = 42\n"
    "class Foo\n"
    "interface val Empty\n"
    "type TupAlias is (Foo iso, NoSup val)\n"
    "type MsgStruct is\n"
    "  (Any val |\n"
    "    (U32, (Empty val | (PairStruct val, NoSup val)), NoSup val))\n"
    "type MsgAlias is\n"
    "  (Any val | (U32, (Empty val | TupAlias), NoSup val))\n"
    "actor RecvStruct\n"
    "  be recv(m: MsgStruct) =>\n"
    "    let _ = m\n"
    "actor RecvAlias\n"
    "  be recv(m: MsgAlias) =>\n"
    "    let _ = m\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let m1: (U32, (String, String), NoSup val) =\n"
    "      (U32(1), (\"a\", \"b\"), recover val NoSup end)\n"
    "    RecvStruct.recv(m1)\n"
    "    let m2: (U32, (String, String), NoSup val) =\n"
    "      (U32(2), (\"c\", \"d\"), recover val NoSup end)\n"
    "    RecvAlias.recv(m2)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  check_send_and_dispatch_share_holder_trace(*module, "RecvStruct", "recv");
  check_send_and_dispatch_share_holder_trace(*module, "RecvAlias", "recv");
}

// Each behaviour takes a union with a tuple member whose element is a union of
// tuples, or of a \nosupertype\ class and another class. Its send and its
// dispatch trace the message with the same holder trace function, which
// calls pony_traceknown_routed.
TEST_F(CodegenTest, TraceNestedTupleUnionSendAndDispatchShareHolder)
{
  const char* src =
    "class \\nosupertype\\ NoSup\n"
    "  var v: U32 = 1\n"
    "struct PairStruct\n"
    "  var n: U32 = 42\n"
    "class Foo\n"
    "  var x: U32 = 2\n"
    "class Bar\n"
    "  var y: U32 = 3\n"
    "type MsgStructTuple is\n"
    "  (Any val |\n"
    "    (U32, ((PairStruct val, NoSup val) | (U32, Foo val)), NoSup val))\n"
    "type MsgCapTuple is\n"
    "  (Any val |\n"
    "    (U32, ((Bar iso, NoSup val) | (U32, Foo val)), NoSup val))\n"
    "type MsgDynVal is\n"
    "  ((U32, Any tag) | (String, (U32, (NoSup iso | Foo val))))\n"
    "type MsgDynTag is\n"
    "  ((U32, Any tag) | (String, (U32, (NoSup iso | Foo tag))))\n"
    "type MsgInlineNosup is\n"
    "  ((U32, Any tag) |\n"
    "    (String, (U32, ((U32, NoSup iso) | (U32, Foo val)))))\n"
    "actor RecvStructTuple\n"
    "  be recv(m: MsgStructTuple) =>\n"
    "    match m\n"
    "    | (let u1: U32, (let u2: U32, let f: Foo val), let n: NoSup val) =>\n"
    "      let _ = (u1, u2, f, n)\n"
    "    end\n"
    "actor RecvCapTuple\n"
    "  be recv(m: MsgCapTuple) =>\n"
    "    match m\n"
    "    | (let u1: U32, (let u2: U32, let f: Foo val), let n: NoSup val) =>\n"
    "      let _ = (u1, u2, f, n)\n"
    "    end\n"
    "actor RecvDynVal\n"
    "  be recv(m: MsgDynVal) =>\n"
    "    match consume m\n"
    "    | (let s: String, (_, let n: NoSup iso)) =>\n"
    "      let _ = (s, consume n)\n"
    "    end\n"
    "actor RecvDynTag\n"
    "  be recv(m: MsgDynTag) =>\n"
    "    match consume m\n"
    "    | (let s: String, (_, let n: NoSup iso)) =>\n"
    "      let _ = (s, consume n)\n"
    "    end\n"
    "actor RecvInlineNosup\n"
    "  be recv(m: MsgInlineNosup) =>\n"
    "    match consume m\n"
    "    | (let s: String, (_, (_, let n: NoSup iso))) =>\n"
    "      let _ = (s, consume n)\n"
    "    end\n"
    "actor Main\n"
    "  fun send_cap(m: MsgCapTuple) =>\n"
    "    RecvCapTuple.recv(consume m)\n"
    "  new create(env: Env) =>\n"
    "    let m1: MsgStructTuple =\n"
    "      (U32(1), (U32(2), recover val Foo end), recover val NoSup end)\n"
    "    RecvStructTuple.recv(m1)\n"
    "    let m2: (U32, (U32, Foo val), NoSup val) =\n"
    "      (U32(1), (U32(2), recover val Foo end), recover val NoSup end)\n"
    "    send_cap(m2)\n"
    "    let m3: MsgDynVal = (\"a\", (U32(1), recover iso NoSup end))\n"
    "    RecvDynVal.recv(consume m3)\n"
    "    let m4: MsgDynTag = (\"b\", (U32(2), recover iso NoSup end))\n"
    "    RecvDynTag.recv(consume m4)\n"
    "    let m5: MsgInlineNosup =\n"
    "      (\"c\", (U32(3), (U32(4), recover iso NoSup end)))\n"
    "    RecvInlineNosup.recv(consume m5)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  const char* actors[] = {
    "RecvStructTuple", "RecvCapTuple", "RecvDynVal", "RecvDynTag",
    "RecvInlineNosup"
  };

  for(const char* name : actors)
    check_send_and_dispatch_share_holder_trace(*module, name, "recv");
}

TEST_F(CodegenTest, IftypeJumpInIfConditionAndBranches)
{
  const char* src =
    "actor Main\n"
    "  fun cond_return[A](): USize =>\n"
    "    if (iftype A <: U32 then return USize(2) else true end) then\n"
    "      USize(0)\n"
    "    else\n"
    "      USize(1)\n"
    "    end\n"
    "  fun cond_and_const_left[A](): USize =>\n"
    "    if true and (iftype A <: U32 then return USize(2) else true end) then\n"
    "      USize(0)\n"
    "    else\n"
    "      USize(1)\n"
    "    end\n"
    "  fun cond_and_var_left[A](b: Bool): USize =>\n"
    "    if b and (iftype A <: U32 then return USize(2) else true end) then\n"
    "      USize(0)\n"
    "    else\n"
    "      USize(1)\n"
    "    end\n"
    "  fun cond_or_var_left[A](b: Bool): USize =>\n"
    "    if b or (iftype A <: U32 then return USize(2) else false end) then\n"
    "      USize(0)\n"
    "    else\n"
    "      USize(1)\n"
    "    end\n"
    "  fun both_branches_jump[A](c: Bool): USize =>\n"
    "    let x = if c then\n"
    "      (iftype A <: U32 then return USize(1) else USize(2) end)\n"
    "    else\n"
    "      (iftype A <: U32 then return USize(3) else USize(4) end)\n"
    "    end\n"
    "    x\n"
    "  new create(env: Env) =>\n"
    "    cond_return[U32]()\n"
    "    cond_return[String]()\n"
    "    cond_and_const_left[U32]()\n"
    "    cond_and_const_left[String]()\n"
    "    cond_and_var_left[U32](true)\n"
    "    cond_and_var_left[String](true)\n"
    "    cond_or_var_left[U32](false)\n"
    "    cond_or_var_left[String](false)\n"
    "    both_branches_jump[U32](true)\n"
    "    both_branches_jump[String](false)";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, IftypeJumpInWhileConditionAndBranches)
{
  const char* src =
    "actor Main\n"
    "  fun cond_return[A](): USize =>\n"
    "    while (iftype A <: U32 then return USize(2) else false end) do\n"
    "      USize(0)\n"
    "    else\n"
    "      USize(1)\n"
    "    end\n"
    "  fun cond_break_val[A](): USize =>\n"
    "    while (iftype A <: U32 then break USize(2) else false end) do\n"
    "      USize(0)\n"
    "    else\n"
    "      USize(1)\n"
    "    end\n"
    "  fun cond_break_noval[A](): USize =>\n"
    "    while (iftype A <: U32 then break else false end) do\n"
    "      USize(0)\n"
    "    else\n"
    "      USize(1)\n"
    "    end\n"
    "  fun cond_continue[A](): USize =>\n"
    "    while (iftype A <: U32 then continue else false end) do\n"
    "      USize(0)\n"
    "    else\n"
    "      USize(1)\n"
    "    end\n"
    "  fun cond_break_val_else_jumps[A](): USize =>\n"
    "    while (iftype A <: U32 then break USize(2) else false end) do\n"
    "      return USize(0)\n"
    "    else\n"
    "      return USize(1)\n"
    "    end\n"
    "  fun all_exits_jump[A](c: Bool): USize =>\n"
    "    let x = while c do\n"
    "      iftype A <: U32 then return USize(1) else USize(2) end\n"
    "    else\n"
    "      iftype A <: U32 then return USize(3) else USize(4) end\n"
    "    end\n"
    "    x\n"
    "  new create(env: Env) =>\n"
    "    cond_return[U32](); cond_return[String]()\n"
    "    cond_break_val[U32](); cond_break_val[String]()\n"
    "    cond_break_noval[U32](); cond_break_noval[String]()\n"
    "    cond_continue[U32](); cond_continue[String]()\n"
    "    cond_break_val_else_jumps[U32](); cond_break_val_else_jumps[String]()\n"
    "    all_exits_jump[U32](true); all_exits_jump[String](false)";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, IftypeJumpInRepeatCondition)
{
  const char* src =
    "actor Main\n"
    "  fun cond_inline_no_else[A](): USize =>\n"
    "    repeat\n"
    "      USize(0)\n"
    "    until (iftype A <: U32 then return USize(2) else true end) end\n"
    "  fun cond_inline_else_jumps[A](c: Bool): USize =>\n"
    "    let x = repeat\n"
    "      if c then break end\n"
    "      USize(0)\n"
    "    until (iftype A <: U32 then return USize(2) else true end) else\n"
    "      return USize(3)\n"
    "    end\n"
    "    x\n"
    "  fun cond_after_continue[A](c: Bool): USize =>\n"
    "    repeat\n"
    "      if c then continue end\n"
    "      return USize(0)\n"
    "    until (iftype A <: U32 then break USize(2) else true end) else\n"
    "      USize(1)\n"
    "    end\n"
    "  fun cond_after_continue_else_jumps[A](c: Bool): USize =>\n"
    "    repeat\n"
    "      if c then continue end\n"
    "      return USize(0)\n"
    "    until (iftype A <: U32 then break USize(2) else true end) else\n"
    "      return USize(1)\n"
    "    end\n"
    "  new create(env: Env) =>\n"
    "    cond_inline_no_else[U32](); cond_inline_no_else[String]()\n"
    "    cond_inline_else_jumps[U32](true)\n"
    "    cond_inline_else_jumps[String](true)\n"
    "    cond_after_continue[U32](true); cond_after_continue[String](true)\n"
    "    cond_after_continue_else_jumps[U32](true)\n"
    "    cond_after_continue_else_jumps[String](true)";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, IftypeJumpInMatchScrutineePatternGuardAndBodies)
{
  const char* src =
    "class val EqBox\n"
    "  fun eq(other: EqBox): Bool => true\n"
    "actor Main\n"
    "  fun scrutinee_jump[A](): USize =>\n"
    "    match (iftype A <: U32 then return USize(2) else U32(1) end)\n"
    "    | U32(1) => USize(0)\n"
    "    else USize(1)\n"
    "    end\n"
    "  fun guard_jump[A](x: U32): USize =>\n"
    "    match x\n"
    "    | let y: U32 if (iftype A <: U32 then return USize(2) else true end) =>\n"
    "      USize(0)\n"
    "    else USize(1)\n"
    "    end\n"
    "  fun prim_pattern_jump[A](x: U32): USize =>\n"
    "    match x\n"
    "    | (iftype A <: U32 then return USize(2) else U32(1) end) => USize(0)\n"
    "    else USize(1)\n"
    "    end\n"
    "  fun class_pattern_jump[A](x: EqBox): USize =>\n"
    "    match x\n"
    "    | (iftype A <: U32 then return USize(2) else EqBox end) => USize(0)\n"
    "    else USize(1)\n"
    "    end\n"
    "  fun tuple_pattern_jump[A](x: (U32, U32)): USize =>\n"
    "    match x\n"
    "    | (let a: U32, (iftype A <: U32 then return USize(2) else U32(1) end)) =>\n"
    "      USize(0)\n"
    "    else USize(1)\n"
    "    end\n"
    "  fun union_pattern_jump[A](x: (U32 | String)): USize =>\n"
    "    match x\n"
    "    | (iftype A <: U32 then return USize(2) else U32(1) end) => USize(0)\n"
    "    | let _: String => USize(3)\n"
    "    else USize(1)\n"
    "    end\n"
    "  fun union_tuple_pattern_jump[A](x: ((U32, U32) | String)): USize =>\n"
    "    match x\n"
    "    | (let a: U32, (iftype A <: U32 then return USize(2) else U32(1) end)) =>\n"
    "      USize(0)\n"
    "    | let _: String => USize(3)\n"
    "    else USize(1)\n"
    "    end\n"
    "  fun all_cases_jump[A](x: U32): USize =>\n"
    "    let r = match x\n"
    "    | U32(1) => iftype A <: U32 then return USize(1) else USize(2) end\n"
    "    else iftype A <: U32 then return USize(3) else USize(4) end\n"
    "    end\n"
    "    r\n"
    "  fun exhaustive_all_jump[A](x: (U32 | U64)): USize =>\n"
    "    let r = match x\n"
    "    | let _: U32 => iftype A <: U32 then return USize(1) else USize(2) end\n"
    "    | let _: U64 => iftype A <: U32 then return USize(3) else USize(4) end\n"
    "    end\n"
    "    r\n"
    "  new create(env: Env) =>\n"
    "    scrutinee_jump[U32](); scrutinee_jump[String]()\n"
    "    guard_jump[U32](1); guard_jump[String](1)\n"
    "    prim_pattern_jump[U32](1); prim_pattern_jump[String](1)\n"
    "    class_pattern_jump[U32](EqBox); class_pattern_jump[String](EqBox)\n"
    "    tuple_pattern_jump[U32]((1, 1)); tuple_pattern_jump[String]((1, 1))\n"
    "    union_pattern_jump[U32](U32(1)); union_pattern_jump[String](\"a\")\n"
    "    union_tuple_pattern_jump[U32]((U32(1), U32(1)))\n"
    "    union_tuple_pattern_jump[String](\"a\")\n"
    "    all_cases_jump[U32](1); all_cases_jump[String](2)\n"
    "    exhaustive_all_jump[U32](U32(1)); exhaustive_all_jump[String](U64(2))";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, IftypeJumpInOperatorsReferencesAndAssignments)
{
  const char* src =
    "class Holder\n"
    "  var x: U32 = 1\n"
    "actor Main\n"
    "  fun unary_not[A](): Bool =>\n"
    "    not (iftype A <: U32 then return true else false end)\n"
    "  fun unary_neg[A](): I32 =>\n"
    "    -(iftype A <: U32 then return 0 else I32(1) end)\n"
    "  fun op_is[A](x: U32): Bool =>\n"
    "    (iftype A <: U32 then return true else x end) is x\n"
    "  fun op_is_rhs[A](x: U32): Bool =>\n"
    "    x is (iftype A <: U32 then return true else x end)\n"
    "  fun op_isnt_lhs[A](x: U32): Bool =>\n"
    "    (iftype A <: U32 then return true else x end) isnt x\n"
    "  fun op_isnt[A](x: U32): Bool =>\n"
    "    x isnt (iftype A <: U32 then return true else x end)\n"
    "  fun prim_binop_infix_lhs[A](): U64 =>\n"
    "    (iftype A <: U32 then return 0 else U64(1) end) + U64(2)\n"
    "  fun prim_binop_infix_rhs[A](): U64 =>\n"
    "    U64(1) + (iftype A <: U32 then return 0 else U64(2) end)\n"
    "  fun prim_binop_call_rhs[A](): U64 =>\n"
    "    U64(1).add(iftype A <: U32 then return 0 else U64(2) end)\n"
    "  fun op_digestof[A](x: U32): USize =>\n"
    "    digestof (iftype A <: U32 then return 0 else x end)\n"
    "  fun field_load[A](h: Holder): U32 =>\n"
    "    (iftype A <: U32 then return 0 else h end).x\n"
    "  fun field_assign[A](h: Holder): U32 =>\n"
    "    (iftype A <: U32 then return 0 else h end).x = 2\n"
    "  fun tuple_elem[A](): U32 =>\n"
    "    (iftype A <: U32 then return 0 else (U32(1), U32(2)) end)._1\n"
    "  fun tuple_assign[A](h: Holder): (U32, U32) =>\n"
    "    var y: U32 = 2\n"
    "    ((iftype A <: U32 then return (0, 0) else h end).x, y) = (3, 4)\n"
    "  fun union_tuple_assign_used[A](h: Holder,\n"
    "    t: ((U32, U32) | (U32, U64))): (U32, (U32 | U64)) =>\n"
    "    var y: (U32 | U64) = U32(2)\n"
    "    ((iftype A <: U32 then return (U32(0), U32(0)) else h end).x, y) = t\n"
    "  fun union_tuple_assign_discarded[A](h: Holder,\n"
    "    t: ((U32, U32) | (U32, U64))): U32 =>\n"
    "    ((iftype A <: U32 then return U32(0) else h end).x, _) = t\n"
    "    h.x\n"
    "  new create(env: Env) =>\n"
    "    let h: Holder ref = Holder\n"
    "    unary_not[U32](); unary_not[String]()\n"
    "    unary_neg[U32](); unary_neg[String]()\n"
    "    op_is[U32](1); op_is[String](1)\n"
    "    op_is_rhs[U32](1); op_is_rhs[String](1)\n"
    "    op_isnt_lhs[U32](1); op_isnt_lhs[String](1)\n"
    "    op_isnt[U32](1); op_isnt[String](1)\n"
    "    prim_binop_infix_lhs[U32](); prim_binop_infix_lhs[String]()\n"
    "    prim_binop_infix_rhs[U32](); prim_binop_infix_rhs[String]()\n"
    "    prim_binop_call_rhs[U32](); prim_binop_call_rhs[String]()\n"
    "    op_digestof[U32](1); op_digestof[String](1)\n"
    "    field_load[U32](h); field_load[String](h)\n"
    "    field_assign[U32](h); field_assign[String](h)\n"
    "    tuple_elem[U32](); tuple_elem[String]()\n"
    "    tuple_assign[U32](h); tuple_assign[String](h)\n"
    "    union_tuple_assign_used[U32](h, (U32(1), U32(2)))\n"
    "    union_tuple_assign_used[String](h, (U32(1), U64(2)))\n"
    "    union_tuple_assign_discarded[U32](h, (U32(1), U32(2)))\n"
    "    union_tuple_assign_discarded[String](h, (U32(1), U64(2)))";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn_jump = find_defined_function_with_prefix(
    *module, "Main$box_union_tuple_assign_used__U32");
  ASSERT_NE(fn_jump, nullptr);
  const auto* y_jump = find_entry_alloca(*fn_jump, "y");
  ASSERT_NE(y_jump, nullptr);
  auto audit_jump = audit_alloca_lifetime(*fn_jump, y_jump);
  EXPECT_EQ(audit_jump.start_count, 1u);
  EXPECT_FALSE(audit_jump.access_while_dead);
  EXPECT_FALSE(audit_jump.start_while_alive);
  EXPECT_FALSE(audit_jump.end_while_dead);

  auto* fn_ok = find_defined_function_with_prefix(
    *module, "Main$box_union_tuple_assign_used__String");
  ASSERT_NE(fn_ok, nullptr);
  const auto* y_ok = find_entry_alloca(*fn_ok, "y");
  ASSERT_NE(y_ok, nullptr);
  auto audit_ok = audit_alloca_lifetime(*fn_ok, y_ok);
  EXPECT_EQ(audit_ok.start_count, 1u);
  EXPECT_EQ(audit_ok.end_count, 1u);
  EXPECT_FALSE(audit_ok.access_while_dead);
  EXPECT_FALSE(audit_ok.start_while_alive);
  EXPECT_FALSE(audit_ok.end_while_dead);
}

TEST_F(CodegenTest, IftypeJumpInCallsFfiAndAddressOf)
{
  std::string builtin = std::string(default_builtin()) +
    "\nprimitive Platform\n  fun linux(): Bool => compile_intrinsic\n";
  set_builtin(builtin.c_str());

  const char* src =
    "use @exit[None](status: I32)\n"
    "use @use_cb[None](...)\n"
    "use @vararg_fn[None](x: I32, ...)\n"
    "class Callee\n"
    "  new ref create() => None\n"
    "  fun g(): U32 => 1\n"
    "  fun add(x: U32): U32 => x\n"
    "  fun cb() => None\n"
    "actor Main\n"
    "  fun take(a: U32, b: U32): U32 => a\n"
    "  fun pos_arg[A](): U32 =>\n"
    "    take(iftype A <: U32 then return 0 else U32(1) end, 2)\n"
    "  fun named_arg[A](): U32 =>\n"
    "    take(where b = (iftype A <: U32 then return 0 else U32(1) end), a = 2)\n"
    "  fun infix_lhs[A](c: Callee): U32 =>\n"
    "    (iftype A <: U32 then return 0 else c end) + U32(1)\n"
    "  fun infix_rhs[A](c: Callee): U32 =>\n"
    "    c + (iftype A <: U32 then return 0 else U32(1) end)\n"
    "  fun receiver_jump[A](c: Callee): U32 =>\n"
    "    (iftype A <: U32 then return 0 else c end).g()\n"
    "  fun ctor_receiver_jump[A](c: Callee): Callee =>\n"
    "    (iftype A <: U32 then return c else c end).create()\n"
    "  fun platform_receiver_jump[A](): Bool =>\n"
    "    let x = (iftype A <: U32 then return true else Platform end).linux()\n"
    "    not x\n"
    "  fun pointer_receiver_jump[A](): Pointer[U8] =>\n"
    "    let p = (iftype A <: U32 then return Pointer[U8] else Pointer[U8] end)"
    "      .create()\n"
    "    p\n"
    "  fun addressof_receiver_jump[A](c: Callee) =>\n"
    "    @use_cb(addressof (iftype A <: U32 then return else c end).cb)\n"
    "  fun ffi_arg_jump[A]() =>\n"
    "    @exit(iftype A <: U32 then return else I32(0) end)\n"
    "  fun ffi_vararg_jump[A]() =>\n"
    "    @vararg_fn(I32(0), iftype A <: U32 then return else I32(1) end)\n"
    "  new create(env: Env) =>\n"
    "    let c: Callee ref = Callee\n"
    "    pos_arg[U32](); pos_arg[String]()\n"
    "    named_arg[U32](); named_arg[String]()\n"
    "    infix_lhs[U32](c); infix_lhs[String](c)\n"
    "    infix_rhs[U32](c); infix_rhs[String](c)\n"
    "    receiver_jump[U32](c); receiver_jump[String](c)\n"
    "    ctor_receiver_jump[U32](c); ctor_receiver_jump[String](c)\n"
    "    platform_receiver_jump[U32](); platform_receiver_jump[String]()\n"
    "    pointer_receiver_jump[U32](); pointer_receiver_jump[String]()\n"
    "    addressof_receiver_jump[U32](c); addressof_receiver_jump[String](c)\n"
    "    ffi_arg_jump[U32](); ffi_arg_jump[String]()\n"
    "    ffi_vararg_jump[U32](); ffi_vararg_jump[String]()";

  TEST_COMPILE(src);
}

TEST_F(CodegenTest, IftypeJumpInReturnBreakTryWithAndBehaviors)
{
  const char* src =
    "class Resource\n"
    "  new ref create() => None\n"
    "  fun ref dispose() => None\n"
    "class Boxed[A]\n"
    "  new create() ? =>\n"
    "    var x: U32 = 1\n"
    "    iftype A <: U32 then error else x = 2 end\n"
    "actor Worker[A]\n"
    "  new create() =>\n"
    "    var x: U32 = 1\n"
    "    iftype A <: U32 then return else x = 2 end\n"
    "  be run() =>\n"
    "    var x: U32 = 1\n"
    "    iftype A <: U32 then return else x = 2 end\n"
    "actor Main\n"
    "  fun partial_return[A](b: Bool): U32 ? =>\n"
    "    if b then\n"
    "      return (iftype A <: U32 then error else U32(1) end)\n"
    "    end\n"
    "    U32(2)\n"
    "  fun break_value[A](): U32 =>\n"
    "    while true do\n"
    "      break (iftype A <: U32 then return 0 else U32(1) end)\n"
    "    else\n"
    "      U32(2)\n"
    "    end\n"
    "  fun try_then_jump[A](b: Bool): USize =>\n"
    "    try\n"
    "      if b then error end\n"
    "      USize(1)\n"
    "    else\n"
    "      USize(2)\n"
    "    then\n"
    "      iftype A <: U32 then return USize(3) else None end\n"
    "    end\n"
    "  fun try_else_error_then_jump[A](b: Bool): USize ? =>\n"
    "    try\n"
    "      if b then error end\n"
    "      USize(1)\n"
    "    else\n"
    "      if b then error end\n"
    "      USize(2)\n"
    "    then\n"
    "      iftype A <: U32 then return USize(3) else None end\n"
    "    end\n"
    "  fun with_body_jump[A](): USize =>\n"
    "    let r = with res = Resource do\n"
    "      iftype A <: U32 then return USize(1) else USize(2) end\n"
    "    end\n"
    "    r\n"
    "  fun with_can_error_body_jump[A](b: Bool): USize ? =>\n"
    "    let r = with res = Resource do\n"
    "      if b then error end\n"
    "      iftype A <: U32 then return USize(1) else USize(2) end\n"
    "    end\n"
    "    r\n"
    "  new create(env: Env) =>\n"
    "    try Boxed[U32].create()? end; try Boxed[String].create()? end\n"
    "    Worker[U32].run(); Worker[String].run()\n"
    "    try partial_return[U32](true)? end\n"
    "    try partial_return[String](true)? end\n"
    "    break_value[U32](); break_value[String]()\n"
    "    try_then_jump[U32](true); try_then_jump[String](false)\n"
    "    try try_else_error_then_jump[U32](true)? end\n"
    "    try try_else_error_then_jump[String](true)? end\n"
    "    with_body_jump[U32](); with_body_jump[String]()\n"
    "    try with_can_error_body_jump[U32](false)? end\n"
    "    try with_can_error_body_jump[String](false)? end";

  TEST_COMPILE(src);
}

// An object held in a union of a tuple and Any val is traced as immutable, and
// one held in a union of a tuple and Any iso as mutable. In a union of tuples
// whose first elements are a tuple and Any val, the send and the dispatch
// trace the message with the same holder trace function.
TEST_F(CodegenTest, TraceAnyUnionMemberPairedWithWeakerTuple)
{
  const char* src =
    "class Foo\n"
    "  var x: U32 = 1\n"
    "actor RecvVal\n"
    "  be recv(m: ((Foo tag, Bool) | Any val)) =>\n"
    "    match m\n"
    "    | let s: String val => let _ = s\n"
    "    end\n"
    "actor RecvIso\n"
    "  be recv(m: ((Foo tag, Bool) | Any iso)) =>\n"
    "    match consume m\n"
    "    | let f: Foo iso => let _ = consume f\n"
    "    end\n"
    "actor RecvNested\n"
    "  be recv(m: (((Foo tag, Bool), U8) | (Any val, U8))) =>\n"
    "    match m\n"
    "    | (let s: String val, let u: U8) => let _ = (s, u)\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let m1: ((Foo tag, Bool) | Any val) = \"hello\"\n"
    "    RecvVal.recv(m1)\n"
    "    let m2: ((Foo tag, Bool) | Any iso) = recover iso Foo end\n"
    "    RecvIso.recv(consume m2)\n"
    "    let m3: (((Foo tag, Bool), U8) | (Any val, U8)) = (\"hi\", U8(1))\n"
    "    RecvNested.recv(m3)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto traces_unknown = [](llvm::Function* fn, uint64_t expected_mode) -> bool
  {
    for(llvm::BasicBlock* block : trace_blocks(fn))
    {
      llvm::BasicBlock& bb = *block;
      for(auto& inst : bb)
      {
        auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
        if((call == nullptr) || (call->getCalledFunction() == nullptr) ||
          (call->getCalledFunction()->getName() != "pony_traceunknown") ||
          (call->arg_size() < 3))
          continue;

        auto* mode = llvm::dyn_cast<llvm::ConstantInt>(call->getArgOperand(2));
        if((mode != nullptr) && (mode->getZExtValue() == expected_mode))
          return true;
      }
    }
    return false;
  };

  auto* val_dispatch = find_defined_function_with_prefix(*module,
    "RecvVal$Dispatch");
  ASSERT_NE(val_dispatch, nullptr);
  EXPECT_TRUE(traces_unknown(val_dispatch, PONY_TRACE_IMMUTABLE));

  auto* iso_dispatch = find_defined_function_with_prefix(*module,
    "RecvIso$Dispatch");
  ASSERT_NE(iso_dispatch, nullptr);
  EXPECT_TRUE(traces_unknown(iso_dispatch, PONY_TRACE_MUTABLE));

  check_send_and_dispatch_share_holder_trace(*module, "RecvNested", "recv");
}

// The modes that the pony_traceknown and pony_traceknown_routed calls in fn
// pass with the descriptor named desc.
static std::vector<uint64_t> desc_modes(llvm::Function* fn,
  llvm::StringRef desc)
{
  std::vector<uint64_t> found;

  for(auto& bb : *fn)
  {
    for(auto& inst : bb)
    {
      auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);

      if((call == nullptr) || (call->getCalledFunction() == nullptr))
        continue;

      auto name = call->getCalledFunction()->getName();

      if((name != "pony_traceknown") && (name != "pony_traceknown_routed"))
        continue;

      auto* d = llvm::dyn_cast<llvm::GlobalValue>(
        call->getArgOperand(2)->stripPointerCasts());

      if((d == nullptr) || (d->getName() != desc))
        continue;

      auto* mode = llvm::dyn_cast<llvm::ConstantInt>(call->getArgOperand(3));
      if(mode != nullptr)
        found.push_back(mode->getZExtValue());
    }
  }

  return found;
}

// The number of pony_traceknown and pony_traceknown_routed calls in fn that
// pass the descriptor named desc, with any mode.
static size_t desc_traces(llvm::Function* fn, llvm::StringRef desc)
{
  size_t count = 0;

  for(auto& bb : *fn)
  {
    for(auto& inst : bb)
    {
      auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);

      if((call == nullptr) || (call->getCalledFunction() == nullptr))
        continue;

      auto name = call->getCalledFunction()->getName();

      if((name != "pony_traceknown") && (name != "pony_traceknown_routed"))
        continue;

      auto* d = llvm::dyn_cast<llvm::GlobalValue>(
        call->getArgOperand(2)->stripPointerCasts());

      if((d != nullptr) && (d->getName() == desc))
        count++;
    }
  }

  return count;
}

// A non-null NullablePointer's struct target is traced with the mode from
// trace_nullable_target_cap, at each level of a nested NullablePointer and
// through a type alias.
TEST_F(CodegenTest, TraceNullablePointerTargetUsesOuterCapability)
{
  const char* src =
    "struct S\n"
    "  var x: U64 = 0\n"
    "  new create() => None\n"
    "struct P\n"
    "  var x: U64 = 0\n"
    "  new create() => None\n"
    "class HoldTag\n"
    "  let x: NullablePointer[S ref] tag = NullablePointer[S ref].none()\n"
    "type SA is S ref\n"
    "type ST is S tag\n"
    "class HoldVal\n"
    "  let x: NullablePointer[S ref] val =\n"
    "    recover val NullablePointer[S ref].none() end\n"
    "class HoldRefIsoBox\n"
    "  let x: NullablePointer[NullablePointer[P box] iso] ref =\n"
    "    NullablePointer[NullablePointer[P box] iso].none()\n"
    "class HoldAliasIso\n"
    "  var x: NullablePointer[SA] iso =\n"
    "    recover iso NullablePointer[SA].none() end\n"
    "class HoldAliasTag\n"
    "  let x: NullablePointer[ST] val =\n"
    "    recover val NullablePointer[ST].none() end\n"
    "class HoldIsoBox\n"
    "  var x: NullablePointer[S box] iso =\n"
    "    recover iso NullablePointer[S box].none() end\n"
    "class HoldBoxIso\n"
    "  let x: NullablePointer[S iso] box = NullablePointer[S iso].none()\n"
    "class HoldRefTrn\n"
    "  let x: NullablePointer[NullablePointer[P box] trn] ref =\n"
    "    NullablePointer[NullablePointer[P box] trn].none()\n"
    "class HoldNested\n"
    "  let x: NullablePointer[NullablePointer[P ref] ref] tag =\n"
    "    NullablePointer[NullablePointer[P ref] ref].none()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    HoldTag; HoldVal; HoldIsoBox; HoldBoxIso; HoldRefTrn; HoldNested\n"
    "    HoldRefIsoBox; HoldAliasIso; HoldAliasTag";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);

  auto modes = [&](const char* prefix, const char* desc)
  {
    auto* fn = find_defined_function_with_prefix(*module, prefix);
    EXPECT_NE(fn, nullptr) << prefix;
    return (fn == nullptr) ? std::vector<uint64_t>{} : desc_modes(fn, desc);
  };

  using v = std::vector<uint64_t>;
  EXPECT_EQ(modes("HoldTag$Trace", "S$Desc"), v{PONY_TRACE_OPAQUE});
  EXPECT_EQ(modes("HoldVal$Trace", "S$Desc"), v{PONY_TRACE_IMMUTABLE});
  EXPECT_EQ(modes("HoldIsoBox$Trace", "S$Desc"), v{PONY_TRACE_IMMUTABLE});
  EXPECT_EQ(modes("HoldBoxIso$Trace", "S$Desc"), v{PONY_TRACE_MUTABLE});
  // ref over trn is ref, then ref over box is box; trn^ over box alone would
  // be val.
  EXPECT_EQ(modes("HoldRefTrn$Trace", "P$Desc"), v{PONY_TRACE_MUTABLE});
  EXPECT_EQ(modes("HoldNested$Trace", "P$Desc"), v{PONY_TRACE_OPAQUE});
  // ref over iso is ref, then ref over box is box; iso^ over box alone would
  // be val.
  EXPECT_EQ(modes("HoldRefIsoBox$Trace", "P$Desc"), v{PONY_TRACE_MUTABLE});
  EXPECT_EQ(modes("HoldAliasIso$Trace", "S$Desc"), v{PONY_TRACE_MUTABLE});
  EXPECT_EQ(modes("HoldAliasTag$Trace", "S$Desc"), v{PONY_TRACE_OPAQUE});
}

// The modes, in order, that a block's calls to pony_traceunknown,
// pony_traceknown and their routed forms pass.
static std::vector<uint64_t> trace_block_modes(llvm::BasicBlock* bb)
{
  std::vector<uint64_t> modes;

  for(auto& inst : *bb)
  {
    auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
    if((call == nullptr) || (call->getCalledFunction() == nullptr))
      continue;

    auto name = call->getCalledFunction()->getName();
    unsigned arg;

    if((name == "pony_traceunknown") || (name == "pony_traceunknown_routed"))
      arg = 2;
    else if((name == "pony_traceknown") || (name == "pony_traceknown_routed"))
      arg = 3;
    else
      continue;

    auto* mode = llvm::dyn_cast<llvm::ConstantInt>(call->getArgOperand(arg));
    if(mode != nullptr)
      modes.push_back(mode->getZExtValue());
  }

  return modes;
}

// The function's only switch instruction, or nullptr if it has none or more
// than one.
static llvm::SwitchInst* only_switch(llvm::Function* fn)
{
  llvm::SwitchInst* sw = nullptr;

  for(llvm::BasicBlock* block : trace_blocks(fn))
  {
    llvm::BasicBlock& bb = *block;
    auto* found = llvm::dyn_cast<llvm::SwitchInst>(bb.getTerminator());

    if(found != nullptr)
    {
      if(sw != nullptr)
        return nullptr;

      sw = found;
    }
  }

  return sw;
}

// The block that sw sends the type id to.
static llvm::BasicBlock* switch_target(llvm::SwitchInst* sw, uint64_t id)
{
  for(auto& entry : sw->cases())
  {
    if(entry.getCaseValue()->getZExtValue() == id)
      return entry.getCaseSuccessor();
  }

  return sw->getDefaultDest();
}

// Checks that the trace function named by prefix has one switch instruction,
// which sends b to a trace with b_mode and, if c isn't null, c to a trace with
// opaque. Also checks that no block other than b's traces with any mode but
// opaque and extra_mode, and, when extra_mode is given, that exactly one trace
// outside b's block uses it.
static void check_union_trace(llvm::Module& module, const char* prefix,
  reach_type_t* b, uint64_t b_mode, reach_type_t* c, int64_t extra_mode = -1)
{
  auto* fn = find_defined_function_with_prefix(module, prefix);
  ASSERT_NE(fn, nullptr) << prefix;
  llvm::SwitchInst* sw = only_switch(fn);
  ASSERT_NE(sw, nullptr) << prefix;
  llvm::BasicBlock* b_block = switch_target(sw, b->type_id);

  EXPECT_EQ(trace_block_modes(b_block), std::vector<uint64_t>{b_mode})
    << prefix;
  if(c != nullptr)
  {
    EXPECT_EQ(trace_block_modes(switch_target(sw, c->type_id)),
      std::vector<uint64_t>{PONY_TRACE_OPAQUE}) << prefix;
  }

  size_t extra = 0;

  for(llvm::BasicBlock* block : trace_blocks(fn))
  {
    llvm::BasicBlock& bb = *block;
    if(&bb == b_block)
      continue;

    for(uint64_t mode : trace_block_modes(&bb))
    {
      if((int64_t)mode == extra_mode)
        extra++;
      else
        EXPECT_EQ(mode, (uint64_t)PONY_TRACE_OPAQUE) << prefix;
    }
  }

  if(extra_mode >= 0)
    EXPECT_EQ(extra, 1u) << prefix;
}

// An alias of an iso is a tag and an alias of a trn is a box. In a
// (T iso! | U val), in either order and through a type alias, the trace
// function traces B, which is a U and not a T, as immutable, and C, which is
// both a T and a U, as opaque: a C there can be a live iso that its owner
// still changes. In a (T trn! | U val), it traces B as immutable, and any T,
// C included, as mutable: the T trn! member holds it as box.
TEST_F(CodegenTest, TraceAliasedUnionMemberAsItsAlias)
{
  const char* src =
    "trait T\n"
    "  fun t(): U8 => 0\n"
    "trait U\n"
    "  fun u(): U8 => 0\n"
    "class B is U\n"
    "class C is (T & U)\n"
    "class HoldIsoAlias\n"
    "  var x: (T iso! | U val)\n"
    "  new create(x': (T iso! | U val)) => x = x'\n"
    "class HoldIsoAliasLast\n"
    "  var x: (U val | T iso!)\n"
    "  new create(x': (U val | T iso!)) => x = x'\n"
    "class HoldTrnAlias\n"
    "  var x: (T trn! | U val)\n"
    "  new create(x': (T trn! | U val)) => x = x'\n"
    "type IsoAlias is (T iso! | U val)\n"
    "class HoldIsoAliasByName\n"
    "  var x: IsoAlias\n"
    "  new create(x': IsoAlias) => x = x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    HoldIsoAlias(recover val B end); HoldIsoAlias(recover val C end)\n"
    "    HoldIsoAliasLast(recover val B end)\n"
    "    HoldIsoAliasLast(recover val C end)\n"
    "    HoldTrnAlias(recover val B end); HoldTrnAlias(recover val C end)\n"
    "    HoldIsoAliasByName(recover val B end)\n"
    "    HoldIsoAliasByName(recover val C end)";

  TEST_COMPILE(src);

  reach_type_t* b = reach_type_name(compile->reach, "B", &opt);
  reach_type_t* c = reach_type_name(compile->reach, "C", &opt);
  ASSERT_NE(b, nullptr);
  ASSERT_NE(c, nullptr);

  auto* module = llvm::unwrap(compile->module);
  check_union_trace(*module, "HoldIsoAlias$Trace", b, PONY_TRACE_IMMUTABLE, c);
  check_union_trace(*module, "HoldIsoAliasLast$Trace", b,
    PONY_TRACE_IMMUTABLE, c);
  check_union_trace(*module, "HoldIsoAliasByName$Trace", b,
    PONY_TRACE_IMMUTABLE, c);

  // A C is held as box and as val, so it gets a mutable trace.
  check_union_trace(*module, "HoldTrnAlias$Trace", b, PONY_TRACE_IMMUTABLE,
    nullptr, PONY_TRACE_MUTABLE);
}

// A C, which is both a T and a U, held in a (T tag | U box), (U box | T tag),
// (T tag | U ref) or (T tag | U trn), can be another actor's object held as
// the T tag member. So the trace function traces C as opaque, and B, which is
// a U and not a T, as mutable.
TEST_F(CodegenTest, TraceBoxRefTrnUnionMemberBesideTagMember)
{
  const char* src =
    "trait T\n"
    "  fun t(): U8 => 0\n"
    "trait U\n"
    "  fun u(): U8 => 0\n"
    "class B is U\n"
    "class C is (T & U)\n"
    "class HoldTagBox\n"
    "  var x: (T tag | U box)\n"
    "  new create(x': (T tag | U box)) => x = x'\n"
    "class HoldBoxTag\n"
    "  var x: (U box | T tag)\n"
    "  new create(x': (U box | T tag)) => x = x'\n"
    "class HoldTagRef\n"
    "  var x: (T tag | U ref)\n"
    "  new create(x': (T tag | U ref)) => x = x'\n"
    "class HoldTagTrn\n"
    "  var x: (T tag | U trn)\n"
    "  new create(x': (T tag | U trn)) => x = consume x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    HoldTagBox(B); HoldTagBox(C)\n"
    "    HoldBoxTag(B); HoldBoxTag(C)\n"
    "    HoldTagRef(B); HoldTagRef(C)\n"
    "    HoldTagTrn(B); HoldTagTrn(C)";

  TEST_COMPILE(src);

  reach_type_t* b = reach_type_name(compile->reach, "B", &opt);
  reach_type_t* c = reach_type_name(compile->reach, "C", &opt);
  ASSERT_NE(b, nullptr);
  ASSERT_NE(c, nullptr);

  auto* module = llvm::unwrap(compile->module);
  check_union_trace(*module, "HoldTagBox$Trace", b, PONY_TRACE_MUTABLE, c);
  check_union_trace(*module, "HoldBoxTag$Trace", b, PONY_TRACE_MUTABLE, c);
  check_union_trace(*module, "HoldTagRef$Trace", b, PONY_TRACE_MUTABLE, c);
  check_union_trace(*module, "HoldTagTrn$Trace", b, PONY_TRACE_MUTABLE, c);
}

// In a (T tag | U val), B is a U and not a T, so a match can take a B val out,
// and the trace function traces a B as immutable. C is both a T and a U, so a
// match can't take a C val out, and the trace function traces a C as opaque.
// The same holds for iso, with B traced as mutable. Three classes provide W
// and not T (B1, B2, B3), and the trace functions of HoldManyVal and
// HoldManyIso trace them as immutable and as mutable, respectively. Through
// the T tag member, every class that provides T (C, C1, C2 and C4) is traced
// as opaque. They outnumber B1, B2 and B3, so opaque is the switch default,
// which the primitive P also takes. In a (T val | U iso) held by
// HoldIsoBesideVal, a match can take B out as iso and C only as val, so B is
// traced as mutable and C as immutable. In a (U val | None) held by
// HoldPlain, nothing a match can take out needs a stronger trace than U val
// gets, and in a (T tag | X val) held by HoldOnlyC, the only X is C2, a class
// that also provides T, so neither trace function has a switch.
TEST_F(CodegenTest, TraceAbstractUnionMemberByRuntimeType)
{
  const char* src =
    "trait T\n"
    "  fun t(): U8 => 0\n"
    "trait U\n"
    "  fun u(): U8 => 0\n"
    "trait W\n"
    "  fun w(): U8 => 0\n"
    "trait X\n"
    "  fun x(): U8 => 0\n"
    "class C2 is (T & X)\n"
    "trait U4\n"
    "  fun u4(): U8 => 0\n"
    "trait Z\n"
    "  fun z(): U8 => 0\n"
    "class B4 is U4\n"
    "class C4 is (T & U4)\n"
    "class D4 is (U4 & Z)\n"
    "class HoldThree\n"
    "  var x: (T tag | U4 iso | Z val)\n"
    "  new create(x': (T tag | U4 iso | Z val)) => x = consume x'\n"
    "class B is U\n"
    "class C is (T & U)\n"
    "class B1 is W\n"
    "class B2 is W\n"
    "class B3 is W\n"
    "class C1 is (T & W)\n"
    "primitive P is W\n"
    "class HoldVal\n"
    "  var x: (T tag | U val)\n"
    "  new create(x': (T tag | U val)) => x = x'\n"
    "class HoldIso\n"
    "  var x: (T tag | U iso)\n"
    "  new create(x': (T tag | U iso)) => x = consume x'\n"
    "class HoldManyVal\n"
    "  var x: (T tag | W val)\n"
    "  new create(x': (T tag | W val)) => x = x'\n"
    "class HoldManyIso\n"
    "  var x: (T tag | W iso)\n"
    "  new create(x': (T tag | W iso)) => x = consume x'\n"
    "class HoldIsoBesideVal\n"
    "  var x: (T val | U iso)\n"
    "  new create(x': (T val | U iso)) => x = consume x'\n"
    "class HoldOnlyC\n"
    "  var x: (T tag | X val)\n"
    "  new create(x': (T tag | X val)) => x = x'\n"
    "class HoldPlain\n"
    "  var x: (U val | None)\n"
    "  new create(x': (U val | None)) => x = x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    HoldVal(recover val B end); HoldVal(recover val C end)\n"
    "    HoldIso(recover iso B end); HoldIso(recover iso C end)\n"
    "    HoldManyVal(recover val B1 end); HoldManyVal(recover val B2 end)\n"
    "    HoldManyVal(recover val B3 end); HoldManyVal(recover val C1 end)\n"
    "    HoldManyVal(P)\n"
    "    HoldManyIso(recover iso B1 end); HoldManyIso(recover iso B2 end)\n"
    "    HoldManyIso(recover iso B3 end); HoldManyIso(recover iso C1 end)\n"
    "    HoldPlain(recover val B end)\n"
    "    HoldIsoBesideVal(recover iso B end)\n"
    "    HoldIsoBesideVal(recover iso C end)\n"
    "    HoldOnlyC(recover val C2 end)\n"
    "    HoldThree(recover iso B4 end); HoldThree(recover iso C4 end)\n"
    "    HoldThree(recover iso D4 end)";

  TEST_COMPILE(src);

  auto id = [&](const char* name) -> uint64_t
  {
    reach_type_t* t = reach_type_name(compile->reach, name, &opt);
    EXPECT_NE(t, nullptr) << name;
    return (t == nullptr) ? UINT64_MAX : t->type_id;
  };

  auto* module = llvm::unwrap(compile->module);

  auto check = [&](const char* name, std::vector<const char*> stronger,
    uint64_t stronger_mode, std::vector<const char*> base, uint64_t base_mode)
  {
    auto* fn = find_defined_function_with_prefix(*module, name);
    ASSERT_NE(fn, nullptr) << name;

    llvm::SwitchInst* sw = only_switch(fn);
    ASSERT_NE(sw, nullptr) << name;

    for(const char* type : stronger)
    {
      EXPECT_EQ(trace_block_modes(switch_target(sw, id(type))),
        std::vector<uint64_t>{stronger_mode}) << name << " " << type;
    }

    for(const char* type : base)
    {
      EXPECT_EQ(trace_block_modes(switch_target(sw, id(type))),
        std::vector<uint64_t>{base_mode}) << name << " " << type;
    }
  };

  // Four opaque classes outnumber three, so opaque is the default.
  for(const char* name : {"HoldManyVal$Trace", "HoldManyIso$Trace"})
  {
    auto* fn = find_defined_function_with_prefix(*module, name);
    ASSERT_NE(fn, nullptr) << name;
    llvm::SwitchInst* sw = only_switch(fn);
    ASSERT_NE(sw, nullptr) << name;
    EXPECT_EQ(switch_target(sw, id("C1")), sw->getDefaultDest()) << name;
    EXPECT_NE(switch_target(sw, id("B1")), sw->getDefaultDest()) << name;
  }

  check("HoldVal$Trace", {"B"}, PONY_TRACE_IMMUTABLE, {"C"},
    PONY_TRACE_OPAQUE);
  check("HoldIso$Trace", {"B"}, PONY_TRACE_MUTABLE, {"C"}, PONY_TRACE_OPAQUE);
  check("HoldManyVal$Trace", {"B1", "B2", "B3"}, PONY_TRACE_IMMUTABLE,
    {"C1", "P"}, PONY_TRACE_OPAQUE);
  check("HoldManyIso$Trace", {"B1", "B2", "B3"}, PONY_TRACE_MUTABLE,
    {"C1", "P"}, PONY_TRACE_OPAQUE);
  check("HoldIsoBesideVal$Trace", {"B"}, PONY_TRACE_MUTABLE, {"C"},
    PONY_TRACE_IMMUTABLE);

  // In a (T tag | U4 iso | Z val), the switch on the type id sends B4 (a U4 and
  // nothing else) to a mutable trace, D4 (a U4 and a Z) to an immutable trace,
  // and C4 (a U4 and a T) to an opaque trace.
  auto* three = find_defined_function_with_prefix(*module, "HoldThree$Trace");
  ASSERT_NE(three, nullptr);
  llvm::SwitchInst* first = nullptr;

  for(llvm::BasicBlock* block : trace_blocks(three))
  {
    llvm::BasicBlock& bb = *block;
    auto* found = llvm::dyn_cast<llvm::SwitchInst>(bb.getTerminator());

    if((found != nullptr) && (first == nullptr))
      first = found;
  }

  ASSERT_NE(first, nullptr);
  EXPECT_EQ(trace_block_modes(switch_target(first, id("B4"))),
    std::vector<uint64_t>{PONY_TRACE_MUTABLE});
  EXPECT_EQ(trace_block_modes(switch_target(first, id("D4"))),
    std::vector<uint64_t>{PONY_TRACE_IMMUTABLE});
  EXPECT_EQ(trace_block_modes(switch_target(first, id("C4"))),
    std::vector<uint64_t>{PONY_TRACE_OPAQUE});

  for(const char* name : {"HoldPlain$Trace", "HoldOnlyC$Trace"})
  {
    auto* fn = find_defined_function_with_prefix(*module, name);
    ASSERT_NE(fn, nullptr) << name;
    size_t switches = 0;
    size_t traces = 0;

    for(llvm::BasicBlock* block : trace_blocks(fn))
    {
      llvm::BasicBlock& bb = *block;
      if(llvm::isa<llvm::SwitchInst>(bb.getTerminator()))
        switches++;

      traces += trace_block_modes(&bb).size();
    }

    // These blocks contain the field's trace calls, so the switch count isn't
    // vacuous.
    EXPECT_GT(traces, 0u) << name;
    EXPECT_EQ(switches, 0u) << name;
  }
}

// The names of the holder trace functions that fn calls. Each call has to use
// the definition's calling convention, which is compile->callconv: the
// declaration in another module has the C convention.
static std::set<std::string> holder_calls(compile_t* compile,
  llvm::Function* fn)
{
  std::set<std::string> names;

  for(auto& bb : *fn)
  {
    for(auto& inst : bb)
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if((call == nullptr) || !is_holder_trace(call->getCalledFunction()))
        continue;

      EXPECT_EQ(call->getCallingConv(), (unsigned)compile->callconv)
        << fn->getName().str();
      names.insert(call->getCalledFunction()->getName().str());
    }
  }

  return names;
}

static std::vector<llvm::Module*> program_modules(compile_t* compile)
{
  std::vector<llvm::Module*> modules;

  for(size_t i = 0; i < compile->per_module_count; i++)
    modules.push_back(llvm::unwrap(compile->per_module_states[i].module));

  return modules;
}

// The modes of the pony_traceunknown and pony_traceknown calls in fn, in
// block order.
static std::vector<uint64_t> trace_modes(llvm::Function* fn)
{
  std::vector<uint64_t> modes;

  for(auto& bb : *fn)
  {
    for(uint64_t mode : trace_block_modes(&bb))
      modes.push_back(mode);
  }

  return modes;
}

// The one holder trace function the named function calls.
static llvm::Function* only_holder_trace(llvm::Module& module,
  const char* prefix)
{
  auto* fn = find_defined_function_with_prefix(module, prefix);
  EXPECT_NE(fn, nullptr) << prefix;

  if(fn == nullptr)
    return nullptr;

  auto holders = holder_traces_called(fn);
  EXPECT_EQ(holders.size(), 1u) << prefix;
  return (holders.size() == 1) ? holders[0] : nullptr;
}

// Every site that traces a value held as one holder type, whose trace tests
// the value's run-time type, calls one trace function for that type: the
// sends, the receiver, a tuple parameter's element, a class field, an Array
// element and a stack root.
TEST_F(CodegenTest, TraceHolderOneFunctionPerHolderType)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "type H is (Foo iso | Bar val)\n"
    "class Holder\n"
    "  var h: H\n"
    "  new create(h': H) => h = consume h'\n"
    "class Spelled\n"
    "  var h: (Foo iso | Bar val)\n"
    "  new create(h': (Foo iso | Bar val)) => h = consume h'\n"
    "actor Recv\n"
    "  be take(h: H) => None\n"
    "  be take_pair(p: (H, U8)) => None\n"
    "actor Main\n"
    "  let _arr: Array[H] = Array[H]\n"
    "  new create(env: Env) =>\n"
    "    let r = Recv\n"
    "    r.take(recover iso Foo end)\n"
    "    r.take(recover val Bar end)\n"
    "    r.take(recover val Bar end)\n"
    "    r.take_pair((recover val Bar end, U8(1)))\n"
    "    _arr.push(recover val Bar end)\n"
    "    Holder(recover val Bar end)\n"
    "    Spelled(recover val Bar end)\n"
    "    run(10)\n"
    "  be run(n: U64) =>\n"
    "    var x: H = recover val Bar end\n"
    "    var i: U64 = 0\n"
    "    while i < n do\n"
    "      sink(Array[U64])\n"
    "      i = i + 1\n"
    "    end\n"
    "    keep(consume x)\n"
    "  fun sink(a: Array[U64]) => None\n"
    "  fun keep(x: H) => None";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  std::set<std::string> all;

  auto sites = [&](const char* what, std::set<std::string> names)
  {
    EXPECT_FALSE(names.empty()) << what;
    all.insert(names.begin(), names.end());
  };

  auto* create = find_defined_function_with_prefix(*module, "Main$tag_create");
  ASSERT_NE(create, nullptr);
  sites("sends", holder_calls(compile, create));

  // Spelled$Trace writes the union out, and the other sites use the alias.
  for(const char* prefix : {"Recv$Dispatch", "Holder$Trace", "Spelled$Trace"})
  {
    auto* fn = find_defined_function_with_prefix(*module, prefix);
    ASSERT_NE(fn, nullptr) << prefix;
    sites(prefix, holder_calls(compile, fn));
  }

  // The tuple parameter's sender splits the tuple and traces its H element.
  std::set<std::string> pair;

  for(auto& fn : *module)
  {
    if(!fn.isDeclaration() && fn.getName().starts_with("Recv$tag_take_pair_"))
    {
      auto names = holder_calls(compile, &fn);
      pair.insert(names.begin(), names.end());
    }
  }

  sites("take_pair", pair);

  // The Array[H] trace function is in the builtin package's module. The stack
  // root x is traced in the loop's gc_finish_roots.
  std::set<std::string> array;
  std::set<std::string> roots;

  for(auto* m : program_modules(compile))
  {
    for(auto& fn : *m)
    {
      if(fn.isDeclaration())
        continue;

      if(fn.getName().starts_with("Array_") && fn.getName().ends_with("$Trace"))
      {
        auto names = holder_calls(compile, &fn);
        array.insert(names.begin(), names.end());
      }

      if(fn.getName().starts_with("gc_finish_roots"))
      {
        auto names = holder_calls(compile, &fn);
        roots.insert(names.begin(), names.end());
      }
    }
  }

  sites("Array trace", array);
  sites("stack root", roots);
  ASSERT_EQ(all.size(), 1u);

  // One definition, with the calls' convention and hidden visibility.
  size_t definitions = 0;

  for(auto* m : program_modules(compile))
  {
    auto* fn = m->getFunction(*all.begin());

    if((fn != nullptr) && !fn->isDeclaration())
    {
      definitions++;
      EXPECT_EQ(fn->getCallingConv(), (unsigned)compile->callconv);
      EXPECT_TRUE(fn->hasHiddenVisibility());
    }
  }

  EXPECT_EQ(definitions, 1u);
}

// The sender traces a value as the parameter type, the same way the receiver
// does. A None, a U64 or an actor sent as (None | U64 | String val | Foo iso
// | Bar) goes through the parameter's trace function, and no other trace call
// in the sender traces it. A None sent as (String val | None) is traced, since
// the receiver traces that parameter.
TEST_F(CodegenTest, TraceHolderSenderTracesAsParameter)
{
  const char* src =
    "class Foo\n"
    "actor Bar\n"
    "actor Recv\n"
    "  be take(x: (None | U64 | String val | Foo iso | Bar)) => None\n"
    "  be take_plain(x: (String val | None)) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let r = Recv\n"
    "    r.take(None)\n"
    "    r.take(U64(7))\n"
    "    r.take(Bar)\n"
    "    plain(r)\n"
    "  fun plain(r: Recv) =>\n"
    "    r.take_plain(None)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* create = find_defined_function_with_prefix(*module, "Main$tag_create");
  ASSERT_NE(create, nullptr);

  size_t holders = 0;
  size_t others = 0;

  for(auto& bb : *create)
  {
    for(auto& inst : bb)
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if((call == nullptr) || (call->getCalledFunction() == nullptr))
        continue;

      auto name = call->getCalledFunction()->getName();

      if(is_holder_trace(call->getCalledFunction()))
        holders++;
      else if(name.starts_with("pony_traceknown") ||
        name.starts_with("pony_traceunknown"))
        others++;
    }
  }

  EXPECT_EQ(holders, 3u);
  EXPECT_EQ(others, 0u);
  EXPECT_EQ(holder_calls(compile, create).size(), 1u);

  auto* plain = find_defined_function_with_prefix(*module, "Main$box_plain");
  ASSERT_NE(plain, nullptr);
  size_t sends = 0;

  for(auto& bb : *plain)
  {
    for(auto& inst : bb)
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if((call != nullptr) && (call->getCalledFunction() != nullptr) &&
        (call->getCalledFunction()->getName() == "pony_gc_send"))
        sends++;
    }
  }

  EXPECT_EQ(sends, 1u);
}

// The trace mode doesn't depend on the order of a union's members, so holder
// types that differ only in that order share one trace function.
TEST_F(CodegenTest, TraceHolderMemberOrderSharesOneFunction)
{
  const char* src =
    "trait T\n"
    "  fun t(): U8 => 0\n"
    "trait U\n"
    "  fun u(): U8 => 0\n"
    "trait V\n"
    "  fun v(): U8 => 0\n"
    "class C is (T & U & V)\n"
    "class HoldOrder1\n"
    "  var x: (T iso | U trn | V val)\n"
    "  new create(x': (T iso | U trn | V val)) => x = consume x'\n"
    "class HoldOrder2\n"
    "  var x: (U trn | T iso | V val)\n"
    "  new create(x': (U trn | T iso | V val)) => x = consume x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    HoldOrder1(recover iso C end); HoldOrder2(recover iso C end)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* first = only_holder_trace(*module, "HoldOrder1$Trace");
  auto* second = only_holder_trace(*module, "HoldOrder2$Trace");
  ASSERT_NE(first, nullptr);
  ASSERT_NE(second, nullptr);
  EXPECT_EQ(first, second);
}

// In a program that takes the fallback (gentrace.c, takes_fallback), the order
// of a union's members can change an object's trace mode. So holder types that
// differ only in that order keep separate trace functions.
TEST_F(CodegenTest, TraceHolderMemberOrderKeepsSeparateFunctionsInFallback)
{
  std::string src = std::string(uncompared_types) +
    "trait T\n"
    "  fun t(): U8 => 0\n"
    "trait U\n"
    "  fun u(): U8 => 0\n"
    "trait V\n"
    "  fun v(): U8 => 0\n"
    "class C is (T & U & V)\n"
    "class G[A: #any*]\n"
    "class HoldOrder1\n"
    "  var x: (T iso | U trn | V val)\n"
    "  new create(x': (T iso | U trn | V val)) => x = consume x'\n"
    "class HoldOrder2\n"
    "  var x: (U trn | T iso | V val)\n"
    "  new create(x': (U trn | T iso | V val)) => x = consume x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    HoldOrder1(recover iso C end); HoldOrder2(recover iso C end)\n"
    "    let g2 = G[Two]\n"
    "    let g1 = G[Mid]\n"
    "    let g3 = G[Three]";

  TEST_COMPILE(src.c_str());
  ASSERT_TRUE(compile->reach->any_typeargs_differ);

  auto* module = llvm::unwrap(compile->module);
  auto* first = only_holder_trace(*module, "HoldOrder1$Trace");
  auto* second = only_holder_trace(*module, "HoldOrder2$Trace");
  ASSERT_NE(first, nullptr);
  ASSERT_NE(second, nullptr);
  EXPECT_NE(first, second);
}

// Holder types that differ only in a member's ephemerality, or only in a
// member's type arguments, keep separate trace functions. A C, which is a T
// and a U, is traced only as opaque through a T iso! member, and immutable
// through a T iso member beside the U val one.
TEST_F(CodegenTest, TraceHolderKeepsEphemeralityAndTypeArguments)
{
  const char* src =
    "trait T\n"
    "  fun t(): U8 => 0\n"
    "trait U\n"
    "  fun u(): U8 => 0\n"
    "class C is (T & U)\n"
    "class Foo\n"
    "class Bar\n"
    "class Box[A]\n"
    "class HoldAlias\n"
    "  var x: (T iso! | U val)\n"
    "  new create(x': (T iso! | U val)) => x = x'\n"
    "class HoldIso\n"
    "  var x: (T iso | U val)\n"
    "  new create(x': (T iso | U val)) => x = consume x'\n"
    "class HoldBoxFoo\n"
    "  var x: (Box[Foo] iso | T val)\n"
    "  new create(x': (Box[Foo] iso | T val)) => x = consume x'\n"
    "class HoldBoxBar\n"
    "  var x: (Box[Bar] iso | T val)\n"
    "  new create(x': (Box[Bar] iso | T val)) => x = consume x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    HoldAlias(recover val C end); HoldIso(recover val C end)\n"
    "    HoldBoxFoo(recover iso Box[Foo] end)\n"
    "    HoldBoxBar(recover iso Box[Bar] end)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* alias = only_holder_trace(*module, "HoldAlias$Trace");
  auto* iso = only_holder_trace(*module, "HoldIso$Trace");
  ASSERT_NE(alias, nullptr);
  ASSERT_NE(iso, nullptr);
  EXPECT_NE(alias, iso);

  auto alias_modes = trace_modes(alias);
  auto iso_modes = trace_modes(iso);
  ASSERT_FALSE(alias_modes.empty());

  for(uint64_t mode : alias_modes)
    EXPECT_EQ(mode, (uint64_t)PONY_TRACE_OPAQUE);

  EXPECT_NE(std::find(iso_modes.begin(), iso_modes.end(),
    (uint64_t)PONY_TRACE_IMMUTABLE), iso_modes.end());

  auto* box_foo = only_holder_trace(*module, "HoldBoxFoo$Trace");
  auto* box_bar = only_holder_trace(*module, "HoldBoxBar$Trace");
  ASSERT_NE(box_foo, nullptr);
  ASSERT_NE(box_bar, nullptr);
  EXPECT_NE(box_foo, box_bar);

  // Each function sends its own Box to a mutable trace, and has no case for
  // the other Box, which it can't hold.
  auto box_mode = [&](llvm::Function* fn, const char* name) -> uint64_t
  {
    reach_type_t* t = reach_type_name(compile->reach, name, &opt);
    EXPECT_NE(t, nullptr) << name;
    llvm::SwitchInst* sw = only_switch(fn);
    EXPECT_NE(sw, nullptr) << name;

    if((t == nullptr) || (sw == nullptr))
      return UINT64_MAX;

    auto modes = trace_block_modes(switch_target(sw, t->type_id));
    return (modes.size() == 1) ? modes[0] : UINT64_MAX;
  };

  auto has_case = [&](llvm::Function* fn, const char* name) -> bool
  {
    reach_type_t* t = reach_type_name(compile->reach, name, &opt);
    llvm::SwitchInst* sw = only_switch(fn);
    EXPECT_NE(t, nullptr) << name;
    EXPECT_NE(sw, nullptr) << name;
    return (t != nullptr) && (sw != nullptr) &&
      (switch_target(sw, t->type_id) != sw->getDefaultDest());
  };

  EXPECT_EQ(box_mode(box_foo, "Box_Foo_ref"), (uint64_t)PONY_TRACE_MUTABLE);
  EXPECT_FALSE(has_case(box_foo, "Box_Bar_ref"));
  EXPECT_EQ(box_mode(box_bar, "Box_Bar_ref"), (uint64_t)PONY_TRACE_MUTABLE);
  EXPECT_FALSE(has_case(box_bar, "Box_Foo_ref"));
}

// For each named type, the trace modes in the block that the switch on the
// type id sends it to. The switch is in the holder trace function that the
// function named by prefix calls.
static std::map<std::string, std::vector<uint64_t>> object_modes(
  compile_t* compile, pass_opt_t* opt, llvm::Module& module,
  const char* prefix, std::vector<const char*> names)
{
  std::map<std::string, std::vector<uint64_t>> modes;
  auto* fn = only_holder_trace(module, prefix);

  if(fn == nullptr)
    return modes;

  llvm::SwitchInst* sw = only_switch(fn);
  EXPECT_NE(sw, nullptr) << prefix;

  if(sw == nullptr)
    return modes;

  for(const char* name : names)
  {
    reach_type_t* t = reach_type_name(compile->reach, name, opt);
    EXPECT_NE(t, nullptr) << prefix << " " << name;

    if(t != nullptr)
      modes[name] = trace_block_modes(switch_target(sw, t->type_id));
  }

  return modes;
}

static const std::vector<uint64_t> only_mutable{PONY_TRACE_MUTABLE};
static const std::vector<uint64_t> only_immutable{PONY_TRACE_IMMUTABLE};
static const std::vector<uint64_t> only_opaque{PONY_TRACE_OPAQUE};

// An intersection member of a union holds an object only when the object
// provides every part of it. A C provides T1 and U but not T2, so it's held
// only through the U member, and gets U's mode.
TEST_F(CodegenTest, TraceObjectThroughIntersectionNeedsEveryPart)
{
  const char* src =
    "trait T1\n"
    "  fun t1(): U8 => 0\n"
    "trait T2\n"
    "  fun t2(): U8 => 0\n"
    "trait U\n"
    "  fun u(): U8 => 0\n"
    "class C is (T1 & U)\n"
    "class D is (T1 & T2 & U)\n"
    "class E is (T1 & T2)\n"
    "class HoldRef\n"
    "  var x: ((T1 ref & T2 ref) | U val)\n"
    "  new create(x': ((T1 ref & T2 ref) | U val)) => x = x'\n"
    "class HoldTag\n"
    "  var x: ((T1 tag & T2 tag) | U val)\n"
    "  new create(x': ((T1 tag & T2 tag) | U val)) => x = x'\n"
    "class HoldRefOrTag\n"
    "  var x: ((T1 ref & T2 ref) | U tag | None)\n"
    "  new create(x': ((T1 ref & T2 ref) | U tag | None)) => x = x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    HoldRef(recover val C end); HoldRef(E)\n"
    "    HoldTag(recover val C end); HoldTag(E)\n"
    "    HoldRefOrTag(recover val C end); HoldRefOrTag(recover val D end)\n"
    "    HoldRefOrTag(E); HoldRefOrTag(None)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);

  auto by_ref = object_modes(compile, &opt, *module, "HoldRef$Trace",
    {"C", "E"});
  EXPECT_EQ(by_ref["C"], only_immutable);
  EXPECT_EQ(by_ref["E"], only_mutable);

  auto by_tag = object_modes(compile, &opt, *module, "HoldTag$Trace",
    {"C", "E"});
  EXPECT_EQ(by_tag["C"], only_immutable);
  EXPECT_EQ(by_tag["E"], only_opaque);

  auto ref_or_tag = object_modes(compile, &opt, *module, "HoldRefOrTag$Trace",
    {"C", "D", "E"});
  EXPECT_EQ(ref_or_tag["C"], only_opaque);
  EXPECT_EQ(ref_or_tag["D"], only_opaque);
  EXPECT_EQ(ref_or_tag["E"], only_mutable);
}

// An object's mode doesn't depend on the order of the holder's members. A C,
// which is a T and a U, is traced as immutable through a T trn member beside
// a U val one, in either order.
TEST_F(CodegenTest, TraceObjectModeIgnoresMemberOrder)
{
  const char* src =
    "trait T\n"
    "  fun t(): U8 => 0\n"
    "trait U\n"
    "  fun u(): U8 => 0\n"
    "class B is T\n"
    "class C is (T & U)\n"
    "class V is U\n"
    "class TrnFirst\n"
    "  var x: (T trn | U val)\n"
    "  new create(x': (T trn | U val)) => x = consume x'\n"
    "class ValFirst\n"
    "  var x: (U val | T trn)\n"
    "  new create(x': (U val | T trn)) => x = consume x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    TrnFirst(recover trn B end); TrnFirst(recover val C end)\n"
    "    TrnFirst(recover val V end)\n"
    "    ValFirst(recover trn B end); ValFirst(recover val C end)\n"
    "    ValFirst(recover val V end)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);

  for(const char* prefix : {"TrnFirst$Trace", "ValFirst$Trace"})
  {
    auto modes = object_modes(compile, &opt, *module, prefix,
      {"B", "C", "V"});
    EXPECT_EQ(modes["B"], only_mutable) << prefix;
    EXPECT_EQ(modes["C"], only_immutable) << prefix;
    EXPECT_EQ(modes["V"], only_immutable) << prefix;
  }
}

// An interface member holds the classes that provide it structurally, and a
// class member holds the same generic class with equivalent type arguments,
// such as Pair[(E2 & E1)] for a Pair[(E1 & E2)] member, which has a reach type
// of its own.
TEST_F(CodegenTest, TraceObjectModeForEachMemberKind)
{
  const char* src =
    "interface I\n"
    "  fun i(): U8\n"
    "trait T\n"
    "  fun t(): U8 => 0\n"
    "trait E1\n"
    "trait E2\n"
    "class K\n"
    "  fun i(): U8 => 0\n"
    "class KT is T\n"
    "  fun i(): U8 => 0\n"
    "class KT2 is T\n"
    "class KT3 is T\n"
    "class P\n"
    "class Pair[A]\n"
    "class HoldInterface\n"
    "  var x: (I val | T tag)\n"
    "  new create(x': (I val | T tag)) => x = x'\n"
    "class HoldPair\n"
    "  var x: (Pair[(E1 & E2)] iso | T val)\n"
    "  new create(x': (Pair[(E1 & E2)] iso | T val)) => x = consume x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    HoldInterface(recover val K end); HoldInterface(KT)\n"
    "    HoldPair(recover iso Pair[(E1 & E2)] end)\n"
    "    HoldPair(recover iso Pair[(E2 & E1)] end)\n"
    "    HoldPair(recover val KT end); HoldPair(recover val KT2 end)\n"
    "    HoldPair(recover val KT3 end)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);

  auto by_interface = object_modes(compile, &opt, *module,
    "HoldInterface$Trace", {"K", "KT"});
  EXPECT_EQ(by_interface["K"], only_immutable);
  EXPECT_EQ(by_interface["KT"], only_opaque);

  auto by_pair = object_modes(compile, &opt, *module, "HoldPair$Trace",
    {"Pair_i2_E1_ref_E2_ref", "Pair_i2_E2_ref_E1_ref", "KT"});
  EXPECT_EQ(by_pair["Pair_i2_E1_ref_E2_ref"], only_mutable);
  EXPECT_EQ(by_pair["Pair_i2_E2_ref_E1_ref"], only_mutable);
  EXPECT_EQ(by_pair["KT"], only_immutable);

  // KT, KT2 and KT3 make the default immutable, so each Pair has a case.
  auto* pair_fn = only_holder_trace(*module, "HoldPair$Trace");
  ASSERT_NE(pair_fn, nullptr);
  llvm::SwitchInst* pair_sw = only_switch(pair_fn);
  ASSERT_NE(pair_sw, nullptr);
  EXPECT_EQ(trace_block_modes(pair_sw->getDefaultDest()), only_immutable);
}

// An actor and a boxed machine word take the switch default, whatever the
// members they're held through, because their trace doesn't depend on the
// mode. Only classes get cases.
TEST_F(CodegenTest, TraceObjectModeLeavesActorsAndMachineWordsToTheDefault)
{
  const char* src =
    "trait T\n"
    "  fun t(): U8 => 0\n"
    "trait X\n"
    "  fun x(): U8 => 0\n"
    "actor A is T\n"
    "class B1 is T\n"
    "class B2 is T\n"
    "class CX is (T & X)\n"
    "class Hold\n"
    "  var x: (A tag | U64 | T ref | X tag)\n"
    "  new create(x': (A tag | U64 | T ref | X tag)) => x = x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Hold(A); Hold(U64(1)); Hold(B1); Hold(B2); Hold(CX)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = only_holder_trace(*module, "Hold$Trace");
  ASSERT_NE(fn, nullptr);
  llvm::SwitchInst* sw = only_switch(fn);
  ASSERT_NE(sw, nullptr);

  auto id = [&](const char* name) -> uint64_t
  {
    reach_type_t* t = reach_type_name(compile->reach, name, &opt);
    EXPECT_NE(t, nullptr) << name;
    return (t == nullptr) ? UINT64_MAX : t->type_id;
  };

  // A is traced as opaque and U64 as immutable through their members, so
  // either would need a case if its mode counted.
  EXPECT_EQ(trace_block_modes(sw->getDefaultDest()), only_mutable);
  EXPECT_EQ(trace_block_modes(switch_target(sw, id("CX"))), only_opaque);
  EXPECT_EQ(sw->getNumCases(), 1u);
  EXPECT_EQ(switch_target(sw, id("A")), sw->getDefaultDest());
  EXPECT_EQ(switch_target(sw, id("U64")), sw->getDefaultDest());
}

// Each intersection member of a holder has its own mode. A K, which is a T1
// and a U, is held through (T1 box & U box), which is ref; a Q, which is an X
// and a U, through (X val & U val), which is val.
TEST_F(CodegenTest, TraceObjectModePerIntersectionMember)
{
  const char* src =
    "trait T1\n"
    "  fun t1(): U8 => 0\n"
    "trait X\n"
    "  fun x(): U8 => 0\n"
    "trait U\n"
    "  fun u(): U8 => 0\n"
    "class K is (T1 & U)\n"
    "class Q is (X & U)\n"
    "class R is (T1 & X & U)\n"
    "class Hold\n"
    "  var x: ((T1 box & U box) | (X val & U val))\n"
    "  new create(x': ((T1 box & U box) | (X val & U val))) => x = x'\n"
    "class HoldWeakFirst\n"
    "  var x: ((X val & U val) | (T1 box & U box))\n"
    "  new create(x': ((X val & U val) | (T1 box & U box))) => x = x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Hold(recover val K end); Hold(recover val Q end)\n"
    "    HoldWeakFirst(recover val R end); HoldWeakFirst(recover val Q end)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto modes = object_modes(compile, &opt, *module, "Hold$Trace",
    {"K", "Q"});
  EXPECT_EQ(modes["K"], only_mutable);
  EXPECT_EQ(modes["Q"], only_immutable);

  // R is held through both intersections, so it gets ref and val, which is
  // mutable, though the first member alone gives val.
  auto weak_first = object_modes(compile, &opt, *module,
    "HoldWeakFirst$Trace", {"R", "Q"});
  EXPECT_EQ(weak_first["R"], only_mutable);
  EXPECT_EQ(weak_first["Q"], only_immutable);
}

// Through a holder with an Any val member, most run-time types take the
// immutable default, and the switch has a case only for each class whose mode
// differs.
TEST_F(CodegenTest, TraceObjectModeListsOnlyExceptions)
{
  const char* src =
    "trait T\n"
    "  fun t(): U8 => 0\n"
    "class C is T\n"
    "class Hold\n"
    "  var x: (Any val | T tag)\n"
    "  new create(x': (Any val | T tag)) => x = x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Hold(\"a\"); Hold(C)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = only_holder_trace(*module, "Hold$Trace");
  ASSERT_NE(fn, nullptr);
  llvm::SwitchInst* sw = only_switch(fn);
  ASSERT_NE(sw, nullptr);
  reach_type_t* c = reach_type_name(compile->reach, "C", &opt);
  ASSERT_NE(c, nullptr);

  EXPECT_EQ(trace_block_modes(sw->getDefaultDest()), only_immutable);
  EXPECT_EQ(sw->getNumCases(), 1u);
  EXPECT_EQ(trace_block_modes(switch_target(sw, c->type_id)), only_opaque);
}

// A field held as an intersection of box parts is ref, so Hold's trace
// function traces it as mutable, even when it holds a val object.
TEST_F(CodegenTest, TraceBoxIntersectionInlineIsMutable)
{
  const char* src =
    "trait T\n"
    "  fun t(): U8 => 0\n"
    "trait U\n"
    "  fun u(): U8 => 0\n"
    "class C is (T & U)\n"
    "class Hold\n"
    "  var x: (T box & U box)\n"
    "  new create(x': (T box & U box)) => x = x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Hold(recover val C end)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Hold$Trace");
  ASSERT_NE(fn, nullptr);
  EXPECT_EQ(trace_modes(fn), only_mutable);
}

// fn's block named name, or nullptr if there is none.
static llvm::BasicBlock* block_named(llvm::Function* fn, llvm::StringRef name)
{
  for(auto& bb : *fn)
  {
    if(bb.getName() == name)
      return &bb;
  }

  return nullptr;
}

// The numbers of pony_traceunknown_routed and pony_traceunknown calls in fn.
static std::pair<size_t, size_t> count_trace_calls(llvm::Function* fn)
{
  size_t routed = 0;
  size_t plain = 0;

  for(auto& bb : *fn)
  {
    for(auto& inst : bb)
    {
      auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);

      if((call == nullptr) || (call->getCalledFunction() == nullptr))
        continue;

      auto name = call->getCalledFunction()->getName();

      if(name == "pony_traceunknown_routed")
        routed++;
      else if(name == "pony_traceunknown")
        plain++;
    }
  }

  return {routed, plain};
}

// Whether value is a function whose name ends with suffix, or a select that
// can choose one.
static bool can_be_function(llvm::Value* value, llvm::StringRef suffix)
{
  if(auto* f = llvm::dyn_cast<llvm::Function>(value))
    return f->getName().ends_with(suffix);

  if(auto* sel = llvm::dyn_cast<llvm::SelectInst>(value))
    return can_be_function(sel->getTrueValue(), suffix) ||
      can_be_function(sel->getFalseValue(), suffix);

  return false;
}

// Whether a block reachable from fn's block named start, which must exist,
// calls a function whose name ends with callee, directly or through a select.
static bool calls_from(llvm::Function* fn, llvm::StringRef start,
  llvm::StringRef callee)
{
  llvm::BasicBlock* first = block_named(fn, start);
  EXPECT_NE(first, nullptr) << start.str();

  if(first == nullptr)
    return false;

  std::set<llvm::BasicBlock*> seen;
  std::vector<llvm::BasicBlock*> pending{first};

  while(!pending.empty())
  {
    llvm::BasicBlock* bb = pending.back();
    pending.pop_back();

    if(!seen.insert(bb).second)
      continue;

    for(auto& inst : *bb)
    {
      auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);

      if((call != nullptr) &&
        can_be_function(call->getCalledOperand(), callee))
        return true;
    }

    for(llvm::BasicBlock* next : llvm::successors(bb))
      pending.push_back(next);
  }

  return false;
}

// Whether value is a TupleWalk or TupleWalkFields function, or a select that
// can choose one.
static bool can_be_walk(llvm::Value* value)
{
  if(auto* f = llvm::dyn_cast<llvm::Function>(value))
    return f->getName().contains("_TupleWalk");

  if(auto* sel = llvm::dyn_cast<llvm::SelectInst>(value))
    return can_be_walk(sel->getTrueValue()) ||
      can_be_walk(sel->getFalseValue());

  return false;
}

// The walks that a function uses. fixed holds the name of each walk that a
// call names, from "_TupleWalk" on, such as "_TupleWalkFields.imm". selects
// counts the calls that use a walk that a select chooses at run time.
struct walk_uses_t
{
  std::set<std::string> fixed;
  size_t selects = 0;
};

// The walks that fn uses: each walk that it calls, and each walk that it
// passes to ponyint_trace_tuple.
static walk_uses_t walk_uses(llvm::Function* fn)
{
  walk_uses_t uses;

  for(auto& bb : *fn)
  {
    for(auto& inst : bb)
    {
      auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);

      if(call == nullptr)
        continue;

      llvm::Value* walk = call->getCalledOperand();
      auto* callee = call->getCalledFunction();

      if((callee != nullptr) && (callee->getName() == "ponyint_trace_tuple"))
        walk = call->getArgOperand(2);

      if(!can_be_walk(walk))
        continue;

      if(auto* f = llvm::dyn_cast<llvm::Function>(walk))
      {
        llvm::StringRef name = f->getName();
        uses.fixed.insert(name.substr(name.find("_TupleWalk")).str());
      } else {
        uses.selects++;
      }
    }
  }

  return uses;
}

// A holder with a member that is an intersection of interfaces, and no tuple
// member, has a box branch, which walks the box's fields.
TEST_F(CodegenTest, TraceBoxThroughInterfaceIntersection)
{
  const char* src =
    "interface Marker\n"
    "class Foo\n"
    "class Bar\n"
    "class Hold\n"
    "  var x: ((Any val & Marker val) | Bar ref)\n"
    "  new create(x': ((Any val & Marker val) | Bar ref)) => x = x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Hold((U8(1), recover val Foo end)); Hold(Bar)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = only_holder_trace(*module, "Hold$Trace");
  ASSERT_NE(fn, nullptr);

  // The intersection is the holder's only interface member, so the walk's
  // mode is known at compile time: the call names the immutable walk, and no
  // select chooses a walk.
  EXPECT_TRUE(calls_from(fn, "box", "_TupleWalkFields.imm"));
  EXPECT_EQ(walk_uses(fn).selects, 0u);
}

// The first switch reachable from fn's block named start.
static llvm::SwitchInst* switch_from(llvm::Function* fn, llvm::StringRef start)
{
  llvm::BasicBlock* first = block_named(fn, start);

  if(first == nullptr)
    return nullptr;

  std::set<llvm::BasicBlock*> seen;
  std::vector<llvm::BasicBlock*> pending{first};

  while(!pending.empty())
  {
    llvm::BasicBlock* bb = pending.front();
    pending.erase(pending.begin());

    if(!seen.insert(bb).second)
      continue;

    if(auto* sw = llvm::dyn_cast<llvm::SwitchInst>(bb->getTerminator()))
      return sw;

    for(llvm::BasicBlock* next : llvm::successors(bb))
      pending.push_back(next);
  }

  return nullptr;
}

// Counts the calls in fn to functions whose name contains part. With callconv
// set, each of those calls has to use that calling convention.
static size_t calls_containing(llvm::Function* fn, const char* part,
  const unsigned* callconv = nullptr)
{
  size_t count = 0;

  for(auto& bb : *fn)
  {
    for(auto& inst : bb)
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if((call == nullptr) || (call->getCalledFunction() == nullptr) ||
        !call->getCalledFunction()->getName().contains(part))
        continue;

      if(callconv != nullptr)
        EXPECT_EQ(*callconv, call->getCallingConv()) << fn->getName().str();

      count++;
    }
  }

  return count;
}

// An alias in a holder counts as the type it names: as a member, as a member
// that names an intersection, as a member that names a union of
// intersections, and as a part of an intersection. An alias to an
// intersection can also be a part of another intersection.
TEST_F(CodegenTest, TraceObjectModeUnfoldsAliasMembers)
{
  const char* src =
    "trait T\n"
    "  fun t(): U8 => 0\n"
    "trait T1\n"
    "  fun t1(): U8 => 0\n"
    "trait T2\n"
    "  fun t2(): U8 => 0\n"
    "trait U\n"
    "  fun u(): U8 => 0\n"
    "trait X\n"
    "  fun x(): U8 => 0\n"
    "type UV is U val\n"
    "type Both is (T1 ref & T2 ref)\n"
    "type UB is U box\n"
    "type BothBox is (T1 box & T2 box)\n"
    "type AB is ((T1 box & U box) | (X val & U val))\n"
    "class B is U\n"
    "class C1 is T\n"
    "class C2 is T\n"
    "class C is (T1 & U)\n"
    "class E is (T1 & T2)\n"
    "class K is (T1 & U)\n"
    "class Q is (X & U)\n"
    "class F is (T1 & T2 & U)\n"
    "class HoldMember\n"
    "  var x: (UV | T tag)\n"
    "  new create(x': (UV | T tag)) => x = x'\n"
    "class HoldIsect\n"
    "  var x: (Both | U val)\n"
    "  new create(x': (Both | U val)) => x = x'\n"
    "class HoldPart\n"
    "  var x: ((T1 box & UB) | (X val & UV))\n"
    "  new create(x': ((T1 box & UB) | (X val & UV))) => x = x'\n"
    "class HoldNested\n"
    "  var x: ((BothBox & U box) | X val)\n"
    "  new create(x': ((BothBox & U box) | X val)) => x = x'\n"
    "class HoldAliasUnion\n"
    "  var x: (AB | None)\n"
    "  new create(x': (AB | None)) => x = x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    HoldMember(recover val B end); HoldMember(C1); HoldMember(C2)\n"
    "    HoldIsect(recover val C end); HoldIsect(E)\n"
    "    HoldPart(recover val K end); HoldPart(recover val Q end)\n"
    "    HoldNested(recover val F end); HoldNested(recover val Q end)\n"
    "    HoldAliasUnion(recover val K end)\n"
    "    HoldAliasUnion(recover val Q end)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);

  auto member = object_modes(compile, &opt, *module, "HoldMember$Trace",
    {"B", "C1"});
  EXPECT_EQ(member["B"], only_immutable);
  EXPECT_EQ(member["C1"], only_opaque);

  auto isect = object_modes(compile, &opt, *module, "HoldIsect$Trace",
    {"C", "E"});
  EXPECT_EQ(isect["C"], only_immutable);
  EXPECT_EQ(isect["E"], only_mutable);

  auto part = object_modes(compile, &opt, *module, "HoldPart$Trace",
    {"K", "Q"});
  EXPECT_EQ(part["K"], only_mutable);
  EXPECT_EQ(part["Q"], only_immutable);

  auto nested = object_modes(compile, &opt, *module, "HoldNested$Trace",
    {"F", "Q"});
  EXPECT_EQ(nested["F"], only_mutable);
  EXPECT_EQ(nested["Q"], only_immutable);

  auto alias_union = object_modes(compile, &opt, *module,
    "HoldAliasUnion$Trace", {"K", "Q"});
  EXPECT_EQ(alias_union["K"], only_mutable);
  EXPECT_EQ(alias_union["Q"], only_immutable);
}

// In a holder that can also hold a box, an object goes through the switch on
// its type id and gets one trace with its mode.
TEST_F(CodegenTest, TraceObjectModeBesideBoxBranch)
{
  const char* src =
    "trait T\n"
    "  fun t(): U8 => 0\n"
    "trait U\n"
    "  fun u(): U8 => 0\n"
    "class Foo\n"
    "class B is U\n"
    "class C is (T & U)\n"
    "class Hold\n"
    "  var x: ((Foo iso, U8) | T tag | U val)\n"
    "  new create(x': ((Foo iso, U8) | T tag | U val)) => x = consume x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Hold((recover iso Foo end, U8(1)))\n"
    "    Hold(recover val B end); Hold(recover val C end)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = only_holder_trace(*module, "Hold$Trace");
  ASSERT_NE(fn, nullptr);
  llvm::SwitchInst* sw = switch_from(fn, "object");
  ASSERT_NE(sw, nullptr);
  reach_type_t* b = reach_type_name(compile->reach, "B", &opt);
  reach_type_t* c = reach_type_name(compile->reach, "C", &opt);
  ASSERT_NE(b, nullptr);
  ASSERT_NE(c, nullptr);

  EXPECT_TRUE(trace_block_modes(sw->getParent()).empty());
  EXPECT_EQ(trace_block_modes(switch_target(sw, b->type_id)), only_immutable);
  EXPECT_EQ(trace_block_modes(switch_target(sw, c->type_id)), only_opaque);
}

// The case values of every switch in a block reachable from fn's block named
// box.
static std::set<uint64_t> box_switch_cases(llvm::Function* fn)
{
  std::set<uint64_t> values;
  llvm::BasicBlock* first = block_named(fn, "box");
  EXPECT_NE(first, nullptr) << fn->getName().str();

  if(first == nullptr)
    return values;

  std::set<llvm::BasicBlock*> seen;
  std::vector<llvm::BasicBlock*> pending{first};

  while(!pending.empty())
  {
    llvm::BasicBlock* bb = pending.back();
    pending.pop_back();

    if(!seen.insert(bb).second)
      continue;

    if(auto* sw = llvm::dyn_cast<llvm::SwitchInst>(bb->getTerminator()))
    {
      for(auto& entry : sw->cases())
        values.insert(entry.getCaseValue()->getZExtValue());
    }

    for(llvm::BasicBlock* next : llvm::successors(bb))
      pending.push_back(next);
  }

  return values;
}

// In a boxed tuple, an element held through a tuple member's
// Pair[(E1 & E2)] iso element is also held by the same generic class with
// equivalent type arguments, Pair[(E2 & E1)], which has a reach type of its
// own. The element's switch on the type id has a case for each Pair type,
// whose mode differs from the default mask, which KT, KT2 and KT3 share.
TEST_F(CodegenTest, TraceBoxObjectModeForEquivalentTypeArguments)
{
  const char* src =
    "trait T\n"
    "  fun t(): U8 => 0\n"
    "trait E1\n"
    "trait E2\n"
    "class KT is T\n"
    "class KT2 is T\n"
    "class KT3 is T\n"
    "class Pair[A]\n"
    "type H is ((Pair[(E1 & E2)] iso, U8) | (T val, U8))\n"
    "class Hold\n"
    "  var x: H\n"
    "  new create(x': H) => x = consume x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Hold((recover iso Pair[(E1 & E2)] end, U8(1)))\n"
    "    Hold((recover iso Pair[(E2 & E1)] end, U8(2)))\n"
    "    Hold((recover val KT end, U8(3)))\n"
    "    Hold((recover val KT2 end, U8(4)))\n"
    "    Hold((recover val KT3 end, U8(5)))";

  TEST_COMPILE(src);

  reach_type_t* pair = reach_type_name(compile->reach, "Pair_i2_E1_ref_E2_ref",
    &opt);
  reach_type_t* equivalent = reach_type_name(compile->reach,
    "Pair_i2_E2_ref_E1_ref", &opt);
  ASSERT_NE(pair, nullptr);
  ASSERT_NE(equivalent, nullptr);

  auto* fn = only_holder_trace(*llvm::unwrap(compile->module), "Hold$Trace");
  ASSERT_NE(fn, nullptr);
  auto cases = box_switch_cases(fn);
  EXPECT_EQ(cases.count(pair->type_id), 1u);
  EXPECT_EQ(cases.count(equivalent->type_id), 1u);
}

// The most calls to pony_traceknown with the opaque mode on fn's second
// parameter, the value it traces, along any path through fn, which must have
// no loops.
static size_t max_opaque_visits(llvm::Function* fn)
{
  llvm::Value* value = fn->getArg(1);
  std::map<llvm::BasicBlock*, size_t> most;
  std::set<llvm::BasicBlock*> active;

  std::function<size_t(llvm::BasicBlock*)> from =
    [&](llvm::BasicBlock* bb) -> size_t
  {
    auto found = most.find(bb);

    if(found != most.end())
      return found->second;

    if(!active.insert(bb).second)
    {
      ADD_FAILURE() << fn->getName().str() << " has a loop";
      return 0;
    }

    size_t here = 0;

    for(auto& inst : *bb)
    {
      auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
      if((call == nullptr) || (call->getCalledFunction() == nullptr) ||
        (call->getCalledFunction()->getName() != "pony_traceknown") ||
        (call->getArgOperand(1) != value))
        continue;

      auto* mode = llvm::dyn_cast<llvm::ConstantInt>(call->getArgOperand(3));
      if((mode != nullptr) && (mode->getZExtValue() == PONY_TRACE_OPAQUE))
        here++;
    }

    size_t after = 0;

    for(llvm::BasicBlock* next : llvm::successors(bb))
      after = std::max(after, from(next));

    active.erase(bb);
    most[bb] = here + after;
    return here + after;
  };

  return from(&fn->getEntryBlock());
}

// A boxed tuple that several tuple members of one arity can hold is visited
// once, as opaque, on any path through the holder trace function, whatever
// the number of members.
TEST_F(CodegenTest, TraceBoxIsVisitedOnceForManyTupleMembers)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "type H is ((Foo iso, U8) | (Foo val, U8) | (Bar ref, U8) | None)\n"
    "class Hold\n"
    "  var x: H\n"
    "  new create(x': H) => x = consume x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Hold((recover iso Foo end, U8(1)))";

  TEST_COMPILE(src);

  auto* fn = only_holder_trace(*llvm::unwrap(compile->module), "Hold$Trace");
  ASSERT_NE(fn, nullptr);
  EXPECT_EQ(max_opaque_visits(fn), 1u);
}

// A tuple alias that is a member of a holder can hold a box, so the holder
// trace function has a box branch, which traces the tuple's Foo with Foo's
// run-time descriptor.
TEST_F(CodegenTest, TraceBoxThroughTupleAliasMember)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "type P is (Foo ref, U8)\n"
    "class Hold\n"
    "  var x: (P | Bar val)\n"
    "  new create(x': (P | Bar val)) => x = x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Hold((Foo, U8(1))); Hold(recover val Bar end)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = only_holder_trace(*module, "Hold$Trace");
  ASSERT_NE(fn, nullptr);
  EXPECT_TRUE(calls_from(fn, "box", "pony_traceknown_routed"));
}

// G[Mid] and G[Two] are one type at run time. In a program with such types, the
// trace mode of a class comes from what a match can take out of the holder:
// - A tag member that can hold a G can hold one that belongs to another actor.
//   No match can then take a G out as anything but a tag, so the trace is
//   opaque.
// - When no tag member can hold a G, a match takes a G out as box, so the trace
//   follows its fields.
// - K[Two] is a Foo[Two], but reach found K[Mid] first.
//   A K still gets the trace of the Foo member.
TEST_F(CodegenTest, TraceHolderWithDifferingTypeArgsFollowsWhatAMatchCanRead)
{
  struct test_t
  {
    const char* holder;
    const char* object;
    std::vector<uint64_t> modes;
  };

  const std::vector<uint64_t> follows{PONY_TRACE_MUTABLE, PONY_TRACE_OPAQUE};
  test_t tests[] = {
    {"(G[Mid] tag | I ref)", "G[Two]", only_opaque},
    {"(Other tag | G[Two] ref)", "G[Two]", follows},
    {"(Other tag | I ref)", "G[Two]", follows},
    {"(Other tag | U[Two] ref)", "G[Two]", follows},
    {"(Foo[Two] tag | Other val)", "K[Two]",
      {PONY_TRACE_IMMUTABLE, PONY_TRACE_OPAQUE}},
    {"(Foo[Two] ref | Other val)", "K[Two]",
      {PONY_TRACE_MUTABLE, PONY_TRACE_IMMUTABLE, PONY_TRACE_OPAQUE}}};

  for(auto& test : tests)
  {
    SCOPED_TRACE(test.holder);
    TearDown();
    SetUp();

    std::string src = std::string(uncompared_types) +
      "interface I\n"
      "  fun only_g(): None\n"
      "trait Foo[A]\n"
      "trait U[A: #any*]\n"
      "class G[A: #any*] is U[A]\n"
      "  var s: String ref = String\n"
      "  fun only_g() => None\n"
      "class K[A] is Foo[A]\n"
      "  var s: String ref = String\n"
      "class Other\n"
      "class Other2[A]\n"
      "class Hold\n"
      "  var early: (K[Mid] tag | None) = None\n"
      "  var x: " + test.holder + "\n"
      "  new create(x': " + test.object + " ref) => x = x'\n"
      "actor Main\n"
      "  var a: (G[Mid] | None) = None\n"
      "  var b: (Other2[Two] | None) = None\n"
      "  var c: (Other2[Mid] | None) = None\n"
      "  var d: (Other2[Three] | None) = None\n"
      "  new create(env: Env) =>\n"
      "    Hold(" + test.object + ")\n";

    TEST_COMPILE(src.c_str());

    EXPECT_TRUE(compile->reach->any_typeargs_differ);

    auto* fn = only_holder_trace(*llvm::unwrap(compile->module), "Hold$Trace");
    ASSERT_NE(fn, nullptr);
    EXPECT_EQ(trace_modes(fn), test.modes);
  }
}

// A K fits S[X iso^] and not S[X iso]. The holder has it only as a tag, so its
// trace must not read the K, which another actor can change.
TEST_F(CodegenTest, TraceOfTagDoesNotUseOtherMemberThroughEphemeral)
{
  for(const char* first : {"X iso^", "X iso"})
  {
    SCOPED_TRACE(first);
    std::string src = std::string("class X\n"
      "class G[A: #any*]\n"
      "interface S[A: #any*]\n"
      "  fun f(): G[A] val\n"
      "class K\n"
      "  var s: String ref = String\n"
      "  fun f(): G[X iso^] val => recover G[X iso^] end\n"
      "class First\n"
      "  var x: (S[") + first + "] val | None) = None\n"
      "class Hold\n"
      "  var x: (S[X iso] val | K tag)\n"
      "  new create(x': K tag) => x = x'\n"
      "actor Main\n"
      "  let _first: First = First\n"
      "  new create(env: Env) => Hold(K)";

    TearDown();
    SetUp();
    TEST_COMPILE(src.c_str());

    auto* fn = only_holder_trace(*llvm::unwrap(compile->module),
      "Hold$Trace");
    ASSERT_NE(fn, nullptr);
    auto modes = trace_modes(fn);
    EXPECT_NE(std::find(modes.begin(), modes.end(),
      (uint64_t)PONY_TRACE_OPAQUE), modes.end());
    EXPECT_EQ(std::find(modes.begin(), modes.end(),
      (uint64_t)PONY_TRACE_IMMUTABLE), modes.end());
  }
}

TEST_F(CodegenTest, TraceTellsEphemeralTypeArgsApart)
{
  // C[X iso] and C[X iso^] are two types at run time. A match can take one from
  // a holder that can also hold the other, so each has its own trace mode.
  struct
  {
    const char* first;
    const char* holder;
    bool traces_fields;
    bool holds_both;
  } tests[] = {
    // Only C[X iso^] is a T[X iso^], and nothing holds a C[X iso].
    {"C[X iso]", "(Other tag | T[X iso^] box)", true, false},
    {"C[X iso^]", "(Other tag | T[X iso^] box)", true, false},
    // The holder can hold another actor's C[X iso] as a tag, and a C[X iso^] as
    // a box, whichever comes first in the program.
    {"C[X iso]", "(U[X iso] tag | T[X iso^] box)", true, true},
    {"C[X iso^]", "(U[X iso] tag | T[X iso^] box)", true, true},
    // Neither can be read.
    {"C[X iso]", "(Other val | T[X iso^] tag)", false, false}};

  for(auto& test : tests)
  {
    SCOPED_TRACE(std::string(test.first) + " in " + test.holder);
    TearDown();
    SetUp();

    std::string src = std::string(
      "class X\n"
      "trait T[A: #any*]\n"
      "trait U[A: #any*]\n"
      "class Other\n"
      "class C[A: #any*] is (T[A] & U[A])\n"
      "  var s: String ref = String\n"
      "class First\n"
      "  var c: (") + test.first + " | None) = None\n"
      "class Second\n"
      "  var c: (C[X iso] | C[X iso^] | None) = None\n"
      "class Hold\n"
      "  var x: " + test.holder + "\n"
      "  new create(x': C[X iso^] ref) => x = x'\n"
      "actor Main\n"
      "  var a: First = First\n"
      "  var b: Second = Second\n"
      "  new create(env: Env) =>\n"
      "    Hold(C[X iso^])\n";

    TEST_COMPILE(src.c_str());

    auto* module = llvm::unwrap(compile->module);
    auto* fn = only_holder_trace(*module, "Hold$Trace");
    ASSERT_NE(fn, nullptr);
    auto modes = trace_modes(fn);
    EXPECT_EQ(std::find(modes.begin(), modes.end(),
      (uint64_t)PONY_TRACE_MUTABLE) != modes.end(), test.traces_fields);

    if(test.holds_both)
    {
      auto each = object_modes(compile, &opt, *module, "Hold$Trace",
        {"C_X_iso", "C_X_isoeph"});
      EXPECT_EQ(each["C_X_iso"], only_opaque);
      EXPECT_EQ(each["C_X_isoeph"], only_mutable);
    }
  }
}

// The number of cases for the type id in the switches in fn.
static size_t switch_cases(llvm::Function* fn, uint32_t type_id)
{
  size_t cases = 0;

  for(auto& block : *fn)
  {
    if(auto* sw = llvm::dyn_cast<llvm::SwitchInst>(block.getTerminator()))
    {
      for(auto& c : sw->cases())
      {
        if(c.getCaseValue()->getZExtValue() == type_id)
          cases++;
      }
    }
  }

  return cases;
}

TEST_F(CodegenTest, TraceFollowsTheFieldsOfOnlyOneOfTwoEphemeralities)
{
  // Hold can hold another actor's C[X iso] as a tag, so the trace must not
  // follow its fields. A C[X iso^] is another type. It's a T[X iso^], so a
  // match can read its fields.
  const char* src =
    "class X\n"
    "trait T[A: #any*]\n"
    "class C[A: #any*] is T[A]\n"
    "  var s: String ref = String\n"
    "class Hold\n"
    "  var c: (C[X iso] tag | T[X iso^] box)\n"
    "  new create(c': C[X iso] tag) => c = c'\n"
    "actor Main\n"
    "  var a: (C[X iso] | None) = None\n"
    "  var b: (C[X iso^] | None) = None\n"
    "  new create(env: Env) =>\n"
    "    Hold(C[X iso])\n";

  TEST_COMPILE(src);

  auto modes = object_modes(compile, &opt, *llvm::unwrap(compile->module),
    "Hold$Trace", {"C_X_iso", "C_X_isoeph"});
  EXPECT_EQ(modes["C_X_iso"], only_opaque);
  EXPECT_EQ(modes["C_X_isoeph"], only_mutable);
}

static const char* const two_traits_source =
  "class X\n"
  "class Other\n"
  "trait T0[A: #any*, B: #any*]\n"
  "trait T1[A: #any*, B: #any*]\n"
  "class C[A: #any*, B: #any*] is (T0[A, B] & T1[A, B])\n"
  "  var s: String ref = String\n"
  "class First\n";

TEST_F(CodegenTest, TraceOfAGenericHolderHasItsOwnTypeArguments)
{
  // A Hold[X iso^] can hold another actor's C[X iso^, X iso] as a tag. A
  // Hold[X iso] can't, and it has another trace function.
  struct
  {
    const char* first;
    const char* box;
  } tests[] = {
    {"  var c: (C[X iso^, X iso] | None) = None\n"
     "  var t: (T1[X iso^, X iso] | None) = None\n", "T1[X iso^, X iso^]"},
    // Both members of the holder fit the object.
    {"  var c: (C[X iso, X iso^] | None) = None\n", "T1[X iso^, X iso]"}};

  for(auto& test : tests)
  {
    SCOPED_TRACE(test.box);
    TearDown();
    SetUp();

    std::string holder = std::string("(T0[A, X iso] tag | ") + test.box +
      " box)";
    std::string src = std::string(two_traits_source) + test.first +
      "  var h: (Hold[X iso] | None) = None\n"
      "class Hold[A: #any*]\n"
      "  var h: " + holder + "\n"
      "  new create(h': " + holder + ") => h = h'\n"
      "actor Main\n"
      "  var a: First = First\n"
      "  new create(env: Env) =>\n"
      "    let c: C[X iso^, X iso] tag = C[X iso^, X iso]\n"
      "    Hold[X iso^](c)\n";

    TEST_COMPILE(src.c_str());

    auto* fn = only_holder_trace(*llvm::unwrap(compile->module),
      "Hold_X_isoeph$Trace");
    ASSERT_NE(fn, nullptr);
    EXPECT_EQ(trace_modes(fn), only_opaque);
  }
}

TEST_F(CodegenTest, TraceSkipsAMemberThatFitsOnlyAnotherEphemerality)
{
  // Hold can hold another actor's object as a tag. The object isn't a T1 of
  // Hold's other member, only a type with another `^` is. So the trace must not
  // follow its fields. The program with a C[X iso^, X iso] can hold that one as
  // a box, and the trace follows the fields of that one only.
  struct
  {
    const char* first;
    const char* holder;
    const char* object;
    bool other_c;
  } tests[] = {
    {"  var t: (T1[X iso^, X iso] | None) = None\n"
     "  var u: (T1[X iso, X iso] | None) = None\n",
     "(C[X iso, X iso] tag | T1[X iso^, X iso] box)", "C[X iso, X iso]",
     false},
    {"  var c: (C[X iso^, X iso] | None) = None\n"
     "  var t: (T1[X iso, X iso] | None) = None\n",
     "(T0[X iso, X iso] tag | T1[X iso^, X iso] box)", "C[X iso, X iso]",
     true}};

  for(auto& test : tests)
  {
    SCOPED_TRACE(test.holder);
    TearDown();
    SetUp();

    std::string src = std::string(two_traits_source) + test.first +
      "class Hold\n"
      "  var h: " + test.holder + "\n"
      "  new create(h': " + test.object + " tag) => h = h'\n"
      "actor Main\n"
      "  var a: First = First\n"
      "  new create(env: Env) =>\n"
      "    Hold(" + test.object + ")\n";

    TEST_COMPILE(src.c_str());

    auto* module = llvm::unwrap(compile->module);

    if(test.other_c)
    {
      auto modes = object_modes(compile, &opt, *module, "Hold$Trace",
        {"C_X_iso_X_iso", "C_X_isoeph_X_iso"});
      EXPECT_EQ(modes["C_X_iso_X_iso"], only_opaque);
      EXPECT_EQ(modes["C_X_isoeph_X_iso"], only_mutable);
    } else {
      auto* fn = only_holder_trace(*module, "Hold$Trace");
      ASSERT_NE(fn, nullptr);
      EXPECT_EQ(trace_modes(fn), only_opaque);
    }
  }
}

TEST_F(CodegenTest, TraceOfATupleIgnoresOneWithAnotherEphemerality)
{
  // The first element of a (C[X iso^, X iso] tag, Other iso) can be another
  // actor's object. That of a (C[X iso, X iso] tag, Other iso) can be read. So
  // naming the second tuple mustn't change the trace.
  std::vector<uint64_t> modes[2];

  for(int i = 0; i < 2; i++)
  {
    TearDown();
    SetUp();

    std::string src = std::string(two_traits_source) +
      "  var b: ((C[X iso^, X iso] tag, Other iso) | None) = None\n" +
      ((i == 0) ? "" :
        "  var a: ((C[X iso, X iso] tag, Other iso) | None) = None\n") +
      "  var c: (C[X iso, X iso] tag | None) = None\n"
      "trait T2\n"
      "class Hold\n"
      "  var h: ((T0[X iso^, X iso] tag, Other iso) | T2 tag | Any iso)\n"
      "  new create(h': ((T0[X iso^, X iso] tag, Other iso) | T2 tag | "
        "Any iso)) => h = consume h'\n"
      "actor Main\n"
      "  var a: First = First\n"
      "  new create(env: Env) =>\n"
      "    let c: C[X iso^, X iso] tag = C[X iso^, X iso]\n"
      "    Hold((c, recover iso Other end))\n";

    TEST_COMPILE(src.c_str());

    auto* fn = only_holder_trace(*llvm::unwrap(compile->module), "Hold$Trace");
    ASSERT_NE(fn, nullptr);
    modes[i] = trace_modes(fn);
  }

  EXPECT_EQ(modes[0], modes[1]);
}

// A match takes a K out of this holder as ref and not as iso, because a K can
// be in the T trn member too. So the trace is mutable, with and without the
// fallback.
TEST_F(CodegenTest, TraceIsoBesideTrnIsMutableInFallback)
{
  for(bool fallback : {true, false})
  {
    SCOPED_TRACE(fallback);
    TearDown();
    SetUp();

    std::string src = std::string(uncompared_types) +
      "class G[A: #any*]\n"
      "trait T\n"
      "class K is T\n"
      "  var s: String ref = String\n"
      "class Other\n"
      "class Hold\n"
      "  var x: (K iso | T trn | Other tag | None) = None\n"
      "  new create() => None\n"
      "  fun ref take() =>\n"
      "    match x = None\n"
      "    | let k: K ref => k.s = String\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    G[Two]\n" +
      (fallback ? "    G[Mid]\n    G[Three]\n" : "") +
      "    let h = Hold.create()\n"
      "    h.x = recover iso K end\n"
      "    h.take()\n";

    TEST_COMPILE(src.c_str());
    EXPECT_EQ(compile->reach->any_typeargs_differ, fallback);
    auto* fn = only_holder_trace(*llvm::unwrap(compile->module), "Hold$Trace");
    ASSERT_NE(fn, nullptr);
    auto modes = trace_modes(fn);
    EXPECT_NE(std::find(modes.begin(), modes.end(),
      (uint64_t)PONY_TRACE_MUTABLE), modes.end());
    EXPECT_EQ(std::find(modes.begin(), modes.end(),
      (uint64_t)PONY_TRACE_IMMUTABLE), modes.end());
  }
}

// In a program where only H is used with type arguments that ponyc can't
// compare (H[Two] and H[Three]), a holder with no H member still gets its modes
// from what a match can take out. A value of the holder is opaque unless its
// type has a case, because reach can miss a type that the holder can hold.
TEST_F(CodegenTest, TraceEveryHolderDefaultsToOpaqueWhenTypeArgsDiffer)
{
  std::string src = std::string(uncompared_types) +
    "class H[A: #any*]\n"
    "class C1\n"
    "  var s: String ref = String\n"
    "class C2\n"
    "  var s: String ref = String\n"
    "class Hold\n"
    "  var x: (C1 ref | C2 val | None)\n"
    "  new create(x': (C1 ref | C2 val | None)) => x = x'\n"
    "class HoldTuple\n"
    "  var x: ((None, (C1 ref | C2 val)) | None)\n"
    "  new create(x': ((None, (C1 ref | C2 val)) | None)) => x = x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: H[Two] ref = H[Two]\n"
    "    let h2: H[Mid] ref = H[Mid]\n"
    "    let h3: H[Three] ref = H[Three]\n"
    "    Hold(C1); Hold(recover val C2 end)\n"
    "    HoldTuple((None, C1)); HoldTuple((None, recover val C2 end))";

  TEST_COMPILE(src.c_str());

  EXPECT_TRUE(compile->reach->any_typeargs_differ);

  for(const char* holder : {"Hold$Trace", "HoldTuple$Trace"})
  {
    auto* fn = only_holder_trace(*llvm::unwrap(compile->module), holder);
    ASSERT_NE(fn, nullptr) << holder;

    for(const char* name : {"C1", "C2"})
    {
      reach_type_t* t = reach_type_name(compile->reach, name, &opt);
      ASSERT_NE(t, nullptr);
      EXPECT_EQ(switch_cases(fn, t->type_id), 1u) << holder << " " << name;
    }
  }
}

// Reach sets any_typeargs_differ when two nominal types are one type at run
// time and the type checker can't compare their type arguments: in any order,
// through an alias, and in a union or a tuple.
TEST_F(CodegenTest, TraceMarksDifferingTypeArgs)
{
  struct
  {
    std::vector<const char*> fields;
    bool differ;
  } tests[] = {
    {{"(G[Two] tag | None)", "(G[Mid] tag | None)", "(G[Three] tag | None)"},
      true},
    {{"(G[Three] tag | None)", "(G[Mid] tag | None)", "(G[Two] tag | None)"},
      true},
    {{"((G[Three] tag | None), U8)", "((G[Mid] tag | None), U8)",
      "((G[Two] tag | None), U8)"}, true},
    {{"(G[Two] tag | None)", "(G[Mid] tag | None)",
      "(G[AlsoThree] tag | None)"}, true},
    {{"(G[Three] tag | None)", "(G[Mid] tag | None)", "(GTwo | None)"}, true},
    {{"(G[Two] tag | None)", "(G[Mid] tag | None)"}, false},
    {{"(G[Three] tag | None)", "(G[Three] tag | U8)"}, false},
    {{"(G[String val] tag | None)", "(G[String val^] tag | U8)"}, false},
    // These are two types at run time.
    {{"(E[String iso] tag | None)", "(E[String iso^] tag | None)"}, false}};

  for(const auto& test : tests)
  {
    TearDown();
    SetUp();

    std::string src = std::string(uncompared_types) +
      "type AlsoThree is Three\n"
      "class G[A]\n"
      "class E[A: #any*]\n"
      "type GTwo is G[Two] tag\n"
      "class Hold\n";
    std::string params;
    std::string sets;

    for(size_t i = 0; i < test.fields.size(); i++)
    {
      std::string n = std::to_string(i);
      src += "  let f" + n + ": " + test.fields[i] + "\n";
      params += (i == 0 ? "a" : ", a") + n + ": " + test.fields[i];
      sets += "    f" + n + " = a" + n + "\n";
    }

    src += "  new create(" + params + ") =>\n" + sets +
      "actor Main\n"
      "  new create(env: Env) => f(None)\n"
      "  fun f(h: (Hold | None)) => None\n";
    SCOPED_TRACE(src);
    TEST_COMPILE(src.c_str());
    EXPECT_EQ(compile->reach->any_typeargs_differ, test.differ);
  }
}

// A union of intersections that all have one mode is traced inline. A union of
// intersections with different modes is traced through the holder trace
// function: a K, which is a T1 and a U, is traced there as mutable through
// (T1 box & U box).
TEST_F(CodegenTest, TraceUnionOfIntersectionsInlineOrHolderFunction)
{
  const char* src =
    "trait T1\n"
    "  fun t1(): U8 => 0\n"
    "trait X\n"
    "  fun x(): U8 => 0\n"
    "trait U\n"
    "  fun u(): U8 => 0\n"
    "class K is (T1 & U)\n"
    "class HoldTag\n"
    "  var x: ((T1 tag & U tag) | (X tag & U tag))\n"
    "  new create(x': ((T1 tag & U tag) | (X tag & U tag))) => x = x'\n"
    "class HoldRefVal\n"
    "  var x: ((T1 box & U box) | (X val & U val))\n"
    "  new create(x': ((T1 box & U box) | (X val & U val))) => x = x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    HoldTag(K); HoldRefVal(recover val K end)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* tag = find_defined_function_with_prefix(*module, "HoldTag$Trace");
  ASSERT_NE(tag, nullptr);
  EXPECT_TRUE(holder_traces_called(tag).empty());
  EXPECT_EQ(trace_modes(tag), only_opaque);

  auto* ref_val = only_holder_trace(*module, "HoldRefVal$Trace");
  ASSERT_NE(ref_val, nullptr);
  EXPECT_EQ(trace_modes(ref_val), only_mutable);
}

// In a program where a type is used with type arguments that ponyc can't
// compare, an intersection is traced inline by its parts:
// (Tr[Two] ref & R2[Two] ref) is traced as mutable, not through a holder
// function.
TEST_F(CodegenTest, TraceIntersectionKeepsInlineTraceWhenTypeArgsDiffer)
{
  std::string src = std::string(uncompared_types) +
    "trait Tr[A: #any*]\n"
    "trait R2[A: #any*]\n"
    "class K[A: #any*] is (Tr[A] & R2[A])\n"
    "  var s: String ref = String\n"
    "class Hold\n"
    "  var early: (K[Three] tag | None) = None\n"
    "  var early_too: (K[Mid] tag | None) = None\n"
    "  var x: (Tr[Two] ref & R2[Two] ref)\n"
    "  new create(x': K[Two] ref) => x = x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Hold(K[Two])";

  TEST_COMPILE(src.c_str());
  ASSERT_TRUE(compile->reach->any_typeargs_differ);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = find_defined_function_with_prefix(*module, "Hold$Trace");
  ASSERT_NE(fn, nullptr);
  EXPECT_TRUE(holder_traces_called(fn).empty());
  auto modes = trace_modes(fn);
  EXPECT_NE(std::find(modes.begin(), modes.end(),
    (uint64_t)PONY_TRACE_MUTABLE), modes.end());
}

// When as many classes get one mode as another, the default is opaque, then
// immutable. One class is held only as val and one also as tag, so opaque is
// the default and the val class gets the one case.
TEST_F(CodegenTest, TraceObjectModeTieGoesToOpaque)
{
  const char* src =
    "trait T\n"
    "  fun t(): U8 => 0\n"
    "trait U\n"
    "  fun u(): U8 => 0\n"
    "class B is U\n"
    "class C is (T & U)\n"
    "class Hold\n"
    "  var x: (T tag | U val)\n"
    "  new create(x': (T tag | U val)) => x = x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Hold(recover val B end); Hold(recover val C end)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = only_holder_trace(*module, "Hold$Trace");
  ASSERT_NE(fn, nullptr);
  llvm::SwitchInst* sw = only_switch(fn);
  ASSERT_NE(sw, nullptr);
  EXPECT_EQ(trace_block_modes(sw->getDefaultDest()), only_opaque);
  EXPECT_EQ(sw->getNumCases(), 1u);
}

// A holder with a tuple member and an Any box member has a box branch that
// can walk a boxed tuple, for one that only the Any box member holds, and can
// trace a boxed tuple's elements with pony_traceknown_routed, for one that
// the tuple member also holds. The holder trace function doesn't call a
// TraceTag function.
TEST_F(CodegenTest, TraceBoxBesideBoxInterfaceWalksOrTracesElements)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class Hold\n"
    "  var x: ((Foo tag, U8) | Any box | Bar tag)\n"
    "  new create(x': ((Foo tag, U8) | Any box | Bar tag)) => x = x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Hold((Foo, U8(1))); Hold((String, U8(2))); Hold(Bar)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = only_holder_trace(*module, "Hold$Trace");
  ASSERT_NE(fn, nullptr);

  // Any box is the holder's only interface member, so the walk's mode is
  // known at compile time: the call names the mutable walk, and no select
  // chooses a walk.
  EXPECT_TRUE(calls_from(fn, "box", "_TupleWalkFields.mut"));
  EXPECT_EQ(walk_uses(fn).selects, 0u);
  EXPECT_TRUE(calls_from(fn, "box", "pony_traceknown_routed"));
  EXPECT_EQ(calls_containing(fn, "_TraceTag"), 0u);
}

// A holder of only tuple members gets a box branch. Its object branch, which
// no value reaches, has no switch.
TEST_F(CodegenTest, TraceTupleOnlyHolderHasBoxBranch)
{
  const char* src =
    "class Foo\n"
    "class Hold\n"
    "  var x: ((Foo iso, U8) | (Foo val, U16))\n"
    "  new create(x': ((Foo iso, U8) | (Foo val, U16))) => x = consume x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Hold((recover iso Foo end, U8(1)))\n"
    "    Hold((recover val Foo end, U16(2)))";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = only_holder_trace(*module, "Hold$Trace");
  ASSERT_NE(fn, nullptr);
  EXPECT_NE(block_named(fn, "box"), nullptr);
  llvm::BasicBlock* object = block_named(fn, "object");
  ASSERT_NE(object, nullptr);
  EXPECT_FALSE(llvm::isa<llvm::SwitchInst>(object->getTerminator()));
}

// The TupleMatch functions that fn calls.
static std::set<llvm::Function*> tuple_matchers_called(llvm::Function* fn)
{
  std::set<llvm::Function*> found;

  for(auto& bb : *fn)
  {
    for(auto& inst : bb)
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);

      if((call != nullptr) && (call->getCalledFunction() != nullptr) &&
        call->getCalledFunction()->getName().contains("_TupleMatch."))
        found.insert(call->getCalledFunction());
    }
  }

  return found;
}

// A holder whose only member that can hold a tuple is one tuple type, such as
// the ((K, V) | _MapEmpty) element of a HashMap's array, holds every tuple
// through that member, and a nested tuple only through the member's element
// type. Its trace function tests no tuple's elements.
TEST_F(CodegenTest, TraceOneTupleMemberHolderTestsNoElements)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class Hold\n"
    "  var x: ((Foo ref, (Bar ref, U8)) | None)\n"
    "  new create(x': ((Foo ref, (Bar ref, U8)) | None)) => x = x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Hold((Foo, (Bar, U8(1)))); Hold(None)";

  TEST_COMPILE(src);

  auto* fn = only_holder_trace(*llvm::unwrap(compile->module), "Hold$Trace");
  ASSERT_NE(fn, nullptr);
  EXPECT_NE(block_named(fn, "box"), nullptr);
  EXPECT_TRUE(tuple_matchers_called(fn).empty());
}

// Two holders whose tuple members have the tuple type (Foo ref, U8) as an
// element test that element with one TupleMatch function.
TEST_F(CodegenTest, TraceNestedTupleTypeHasOneMatcherAcrossHolders)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "type H1 is (((Foo ref, U8), U8) | (Bar val, U8))\n"
    "type H2 is (((Foo ref, U8), U16) | (Bar val, U16))\n"
    "class Hold1\n"
    "  var x: H1\n"
    "  new create(x': H1) => x = x'\n"
    "class Hold2\n"
    "  var x: H2\n"
    "  new create(x': H2) => x = x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Hold1(((Foo, U8(1)), U8(2))); Hold1((recover val Bar end, U8(3)))\n"
    "    Hold2(((Foo, U8(1)), U16(2))); Hold2((recover val Bar end, U16(3)))";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);

  // The matchers that the matchers of a holder's members call.
  auto nested = [&](const char* prefix)
  {
    std::set<llvm::Function*> found;
    auto* fn = only_holder_trace(*module, prefix);

    if(fn == nullptr)
      return found;

    for(auto* member : tuple_matchers_called(fn))
    {
      for(auto* inner : tuple_matchers_called(member))
        found.insert(inner);
    }

    return found;
  };

  auto first = nested("Hold1$Trace");
  auto second = nested("Hold2$Trace");
  EXPECT_EQ(first.size(), 1u);
  EXPECT_EQ(first, second);
}

// A run-time type that matches a concrete member as the same nominal type,
// with a reach type of its own, makes the holder's traces routed when that
// type is routed.
TEST_F(CodegenTest, TraceObjectModeIsRoutedForAnEquivalentNominalType)
{
  const char* src =
    "trait T\n"
    "  fun t(): U8 => 0\n"
    "trait E1\n"
    "trait E2\n"
    "class Pair[A]\n"
    "  var x: U64 = 7\n"
    "class D is T\n"
    "struct S\n"
    "  embed p: Pair[(E2 & E1)] = Pair[(E2 & E1)]\n"
    "  new create() => None\n"
    "class Hold\n"
    "  var x: (Pair[(E1 & E2)] iso | T val)\n"
    "  new create(x': (Pair[(E1 & E2)] iso | T val)) => x = consume x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s: S val = recover S end\n"
    "    Hold(recover iso Pair[(E1 & E2)] end); Hold(recover val D end)";

  TEST_COMPILE(src);

  reach_type_t* pair = reach_type_name(compile->reach, "Pair_i2_E1_ref_E2_ref",
    &opt);
  reach_type_t* embedded = reach_type_name(compile->reach,
    "Pair_i2_E2_ref_E1_ref", &opt);
  ASSERT_NE(pair, nullptr);
  ASSERT_NE(embedded, nullptr);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = only_holder_trace(*module, "Hold$Trace");
  ASSERT_NE(fn, nullptr);
  auto [routed, plain] = count_trace_calls(fn);
  EXPECT_GT(routed, 0u);
  EXPECT_EQ(plain, 0u);
}

// An object held through a holder that can reach a routed type is traced with
// the routed call, whatever its mode.
TEST_F(CodegenTest, TraceObjectModeIsRoutedWhenTheHolderCanBeRouted)
{
  const char* src =
    "trait T\n"
    "  fun t(): U8 => 0\n"
    "class C\n"
    "  var x: U64 = 7\n"
    "class D is T\n"
    "struct A\n"
    "  embed c: C = C\n"
    "  new create() => None\n"
    "class Hold\n"
    "  var x: (C iso | T val)\n"
    "  new create(x': (C iso | T val)) => x = consume x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: A val = recover A end\n"
    "    Hold(recover iso C end); Hold(recover val D end)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = only_holder_trace(*module, "Hold$Trace");
  ASSERT_NE(fn, nullptr);
  auto [routed, plain] = count_trace_calls(fn);
  EXPECT_GT(routed, 0u);
  EXPECT_EQ(plain, 0u);
}

// A holder whose boxed tuple member has an element whose own trace tests the
// run-time type traces that element itself, with pony_traceknown_routed: it
// calls no other holder trace function.
TEST_F(CodegenTest, TraceHolderTracesNestedDynamicElementItself)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class HoldNested\n"
    "  var x: (((Foo iso | Bar val), U8) | None)\n"
    "  new create(x': (((Foo iso | Bar val), U8) | None)) => x = consume x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    HoldNested((recover val Bar end, U8(1)))";

  TEST_COMPILE(src);

  auto* holder = only_holder_trace(*llvm::unwrap(compile->module),
    "HoldNested$Trace");
  ASSERT_NE(holder, nullptr);
  EXPECT_TRUE(holder_calls(compile, holder).empty());

  EXPECT_GT(calls_containing(holder, "pony_traceknown_routed"), 0u);

  for(auto* m : program_modules(compile))
    EXPECT_FALSE(llvm::verifyModule(*m, &llvm::errs()));
}

// An actor can implement an interface's behaviour with a wider parameter
// type. Its dispatch traces the message as its own parameter type, so a send
// through the interface has to trace the same way: the sender doesn't inline
// the interface's trace, whose mode for a Foo (mutable) differs from the
// actor's (immutable).
TEST_F(CodegenTest, TraceHolderInterfaceSendTracesAsTheActor)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "interface tag I\n"
    "  be take(x: (Foo iso | Bar val))\n"
    "actor A is I\n"
    "  be take(x: (Foo iso | Any val)) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = A\n"
    "    let i: I = a\n"
    "    i.take(recover iso Foo end)\n"
    "    a.take(recover val Foo end)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* create = find_defined_function_with_prefix(*module, "Main$tag_create");
  auto* dispatch = find_defined_function_with_prefix(*module, "A$Dispatch");
  ASSERT_NE(create, nullptr);
  ASSERT_NE(dispatch, nullptr);

  auto received = holder_calls(compile, dispatch);
  ASSERT_FALSE(received.empty());

  for(auto& name : holder_calls(compile, create))
    EXPECT_EQ(received.count(name), 1u) << name;
}

// An interface send whose parameter types are the actor's, with one written
// through a type alias, still traces at the send site: the sender calls the
// holder trace function itself.
TEST_F(CodegenTest, TraceHolderInterfaceSendWithTheActorsTypesIsInlined)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "type H is (Foo iso | Bar val)\n"
    "interface tag I\n"
    "  be take(x: H)\n"
    "actor A is I\n"
    "  be take(x: (Foo iso | Bar val)) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i: I = A\n"
    "    i.take(recover iso Foo end)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* create = find_defined_function_with_prefix(*module, "Main$tag_create");
  auto* dispatch = find_defined_function_with_prefix(*module, "A$Dispatch");
  ASSERT_NE(create, nullptr);
  ASSERT_NE(dispatch, nullptr);

  auto sent = holder_calls(compile, create);
  ASSERT_EQ(sent.size(), 1u);
  EXPECT_EQ(holder_calls(compile, dispatch), sent);
}

// A value held through tag, in a program that has a tuple type, makes one call
// to TraceTag. The walk is defined once. The runtime calls it, so it has the C
// convention.
TEST_F(CodegenTest, TraceTagHolderWalksBoxedTuples)
{
  const char* src =
    "trait T\n"
    "class Bar is T\n"
    "actor Recv\n"
    "  be take(x: Any tag) => None\n"
    "  be take_trait(x: T tag) => None\n"
    "  be take_inline(x: ((Any tag, U8) | None)) => None\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let r = Recv\n"
    "    r.take((U64(1), U8(2)))\n"
    "    r.take_trait(Bar)\n"
    "    let inner: (U64 | None) = U64(1)\n"
    "    r.take_inline(((inner, U8(2)), U8(3)))";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* create = find_defined_function_with_prefix(*module, "Main$tag_create");
  ASSERT_NE(create, nullptr);

  unsigned pony_callconv = compile->callconv;
  EXPECT_EQ(calls_containing(create, "_TraceTag", &pony_callconv), 1u);

  // No tuple provides T, so a T tag holder doesn't call TraceTag.
  bool found_trait = false;
  bool found_trait_send = false;

  for(auto& fn : *module)
  {
    if(fn.isDeclaration() || !fn.getName().starts_with("Recv$tag_take_trait"))
      continue;

    found_trait = true;
    EXPECT_EQ(calls_containing(&fn, "_TraceTag"), 0u) << fn.getName().str();
    // The sender traces the message; the behaviour's body doesn't.
    if(fn.getName().ends_with("__send"))
    {
      found_trait_send = true;
      EXPECT_EQ(calls_containing(&fn, "pony_traceunknown"), 1u)
        << fn.getName().str();
    }
  }

  EXPECT_TRUE(found_trait);
  EXPECT_TRUE(found_trait_send);

  // The opaque walk is defined once, in one module, hidden and with the C
  // convention. Each TraceTag function calls ponyint_trace_tuple once, passing
  // that walk. Calls to the fields walk use the Pony convention.
  llvm::Function* walk = nullptr;
  size_t walks = 0;

  for(auto* m : program_modules(compile))
  {
    for(auto& fn : *m)
    {
      if(!fn.isDeclaration() && fn.getName().contains("_TupleWalk.opaque"))
      {
        walk = &fn;
        walks++;
        EXPECT_EQ(fn.getCallingConv(), (unsigned)llvm::CallingConv::C);
        EXPECT_TRUE(fn.hasHiddenVisibility());
      }
    }
  }

  ASSERT_EQ(walks, 1u);
  size_t tag_traces = 0;
  size_t fields_calls = 0;

  for(auto& fn : *module)
  {
    if(fn.isDeclaration())
      continue;

    if(fn.getName().contains("_TraceTag"))
    {
      tag_traces++;
      size_t passes_walk = 0;

      for(auto& bb : fn)
      {
        for(auto& inst : bb)
        {
          auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
          if((call != nullptr) && (call->getCalledFunction() != nullptr) &&
            (call->getCalledFunction()->getName() == "ponyint_trace_tuple") &&
            (call->getArgOperand(2) == walk))
            passes_walk++;
        }
      }

      EXPECT_EQ(passes_walk, 1u) << fn.getName().str();
    }

    fields_calls += calls_containing(&fn, "_TupleWalkFields.opaque",
      &pony_callconv);
  }

  EXPECT_GE(tag_traces, 1u);

  // The walk over a box, and the trace of the inline tuple under take_inline's
  // Any tag element, both call the fields walk.
  EXPECT_GE(fields_calls, 2u);
}

// A NullablePointer element of a tuple in a union is traced with the
// descriptor of its struct target, at every nesting level, in either member
// order, and through an alias. A tag NullablePointer's target is traced as
// opaque. An element written as an alias counts as the type it names, with
// any capability written on the alias.
TEST_F(CodegenTest, TraceNullablePointerBoxElementByTargetDescriptor)
{
  const char* src =
    "struct S\n"
    "  var x: U64 = 0\n"
    "  new create() => None\n"
    "struct P\n"
    "  var x: U64 = 0\n"
    "  new create() => None\n"
    "struct Q\n"
    "  var x: U64 = 0\n"
    "  new create() => None\n"
    "struct R\n"
    "  var x: U64 = 0\n"
    "  new create() => None\n"
    "type NPR is NullablePointer[R ref]\n"
    "struct T\n"
    "  var x: U64 = 0\n"
    "  new create() => None\n"
    "type NPT is NullablePointer[T ref]\n"
    "class ValFirst\n"
    "  var x: ((NullablePointer[S ref] val, U32) |\n"
    "    (NullablePointer[S ref] ref, U32) | None) = None\n"
    "class RefFirst\n"
    "  var x: ((NullablePointer[S ref] ref, U32) |\n"
    "    (NullablePointer[S ref] val, U32) | None) = None\n"
    "class NestedValFirst\n"
    "  var x: ((NullablePointer[NullablePointer[P box] iso] val, U32) |\n"
    "    (NullablePointer[NullablePointer[P box] iso] ref, U32) |\n"
    "    None) = None\n"
    "class NestedRefFirst\n"
    "  var x: ((NullablePointer[NullablePointer[P box] iso] ref, U32) |\n"
    "    (NullablePointer[NullablePointer[P box] iso] val, U32) |\n"
    "    None) = None\n"
    "class TagOnly\n"
    "  var x: ((NullablePointer[Q ref] tag, U32) | None) = None\n"
    "class Aliased\n"
    "  var x: ((NPR val, U32) | (NPR, U32) | None) = None\n"
    "class AliasedRefFirst\n"
    "  var x: ((NPR, U32) | (NPR val, U32) | None) = None\n"
    "class TagAliased\n"
    "  var x: ((NPT tag, U32) | None) = None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    ValFirst; RefFirst; NestedValFirst; NestedRefFirst; TagOnly; Aliased\n"
    "    AliasedRefFirst; TagAliased";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);

  auto traced = [&](const char* prefix, const char* desc)
  {
    auto* fn = only_holder_trace(*module, prefix);
    ASSERT_NE(fn, nullptr) << prefix;
    EXPECT_GT(desc_traces(fn, desc), 0u) << prefix;
  };

  traced("ValFirst$Trace", "S$Desc");
  traced("RefFirst$Trace", "S$Desc");
  traced("NestedValFirst$Trace", "P$Desc");
  traced("NestedRefFirst$Trace", "P$Desc");
  traced("Aliased$Trace", "R$Desc");
  traced("AliasedRefFirst$Trace", "R$Desc");

  auto all_opaque = [&](const char* prefix, const char* desc)
  {
    auto* fn = only_holder_trace(*module, prefix);
    ASSERT_NE(fn, nullptr) << prefix;
    auto modes = desc_modes(fn, desc);
    EXPECT_FALSE(modes.empty()) << prefix;

    for(uint64_t mode : modes)
      EXPECT_EQ(mode, (uint64_t)PONY_TRACE_OPAQUE) << prefix;
  };

  all_opaque("TagOnly$Trace", "Q$Desc");
  all_opaque("TagAliased$Trace", "T$Desc");
}

// The field at index of the descriptor of the reach type named name.
static llvm::Constant* desc_entry(compile_t* compile, pass_opt_t* opt,
  const char* name, unsigned index)
{
  reach_type_t* t = reach_type_name(compile->reach, name, opt);

  if(t == NULL)
  {
    ADD_FAILURE() << "no reachable type " << name;
    return nullptr;
  }

  auto* desc = llvm::dyn_cast<llvm::GlobalVariable>(
    llvm::unwrap(((compile_type_t*)t->c_type)->desc));

  if((desc == nullptr) || !desc->hasInitializer())
  {
    ADD_FAILURE() << name << " has no descriptor";
    return nullptr;
  }

  return desc->getInitializer()->getAggregateElement(index);
}

// Whether the descriptor of the reach type named name has a trace function.
static bool desc_has_trace(compile_t* compile, pass_opt_t* opt,
  const char* name)
{
  auto* trace = desc_entry(compile, opt, name, DESC_TRACE);
  return (trace != nullptr) && !trace->isNullValue();
}

// Whether the descriptor of the reach type named name has
// PONY_TUPLE_HAS_TRACED_ELEMENT in its embed flags.
static bool desc_has_traced_element(compile_t* compile, pass_opt_t* opt,
  const char* name)
{
  auto* flags = llvm::dyn_cast_or_null<llvm::ConstantInt>(
    desc_entry(compile, opt, name, DESC_EMBED_FLAGS));
  EXPECT_NE(flags, nullptr) << name;
  return (flags != nullptr) &&
    ((flags->getZExtValue() & PONY_TUPLE_HAS_TRACED_ELEMENT) != 0);
}

// The source of a program that boxes a tuple with an object element and a
// tuple of machine words. With fallback, it also uses one generic type with
// type arguments that ponyc can't compare, which makes the program take the
// fallback.
static std::string boxed_tuples_src(bool fallback)
{
  std::string src = std::string(uncompared_types) +
    "class Foo\n"
    "  var x: U8 = 0\n"
    "class G[A]\n"
    "actor Recv\n"
    "  be take(x: Any val) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let r = Recv\n"
    "    r.take((recover val Foo end, U64(1)))\n"
    "    r.take((U64(2), U64(3)))\n";

  if(fallback)
    src +=
      "    let g2 = G[Two]\n"
      "    let g1 = G[Mid]\n"
      "    let g3 = G[Three]";

  return src;
}

// A boxed tuple's descriptor has no trace function: code that walks its
// fields traces its elements. In a program that takes the fallback, a
// tuple with an element to trace still has a trace function.
TEST_F(CodegenTest, TraceBoxedTupleHasTraceFunctionOnlyInFallback)
{
  for(bool fallback : {false, true})
  {
    SCOPED_TRACE(fallback ? "fallback" : "no fallback");
    TEST_COMPILE(boxed_tuples_src(fallback).c_str());
    ASSERT_EQ(compile->reach->any_typeargs_differ, fallback);

    EXPECT_EQ(desc_has_trace(compile, &opt, "t2_Foo_val_U64_val"), fallback);
    EXPECT_FALSE(desc_has_trace(compile, &opt, "t2_U64_val_U64_val"));
  }
}

// PONY_TUPLE_HAS_TRACED_ELEMENT is set on the descriptor of a tuple with an
// element the GC traces and not on one of machine words, whether or not the
// program takes the fallback.
TEST_F(CodegenTest, TraceTupleFlagMarksTracedElements)
{
  for(bool fallback : {false, true})
  {
    SCOPED_TRACE(fallback ? "fallback" : "no fallback");
    TEST_COMPILE(boxed_tuples_src(fallback).c_str());

    EXPECT_TRUE(desc_has_traced_element(compile, &opt, "t2_Foo_val_U64_val"));
    EXPECT_FALSE(desc_has_traced_element(compile, &opt,
      "t2_U64_val_U64_val"));
  }
}

// Whether value is a load of the descriptor field at index.
static bool loads_desc_field(compile_t* compile, llvm::Value* value,
  unsigned index)
{
  auto* load = llvm::dyn_cast<llvm::LoadInst>(value);
  if(load == nullptr)
    return false;

  auto* gep = llvm::dyn_cast<llvm::GetElementPtrInst>(
    load->getPointerOperand());
  if((gep == nullptr) ||
    (gep->getSourceElementType() != llvm::unwrap(compile->descriptor_type)))
    return false;

  auto* last = llvm::dyn_cast<llvm::ConstantInt>(
    gep->getOperand(gep->getNumOperands() - 1));
  return (last != nullptr) && (last->getZExtValue() == index);
}

// Whether cond tests a descriptor for PONY_TUPLE_HAS_TRACED_ELEMENT.
static bool is_flag_test(compile_t* compile, llvm::Value* cond)
{
  auto* cmp = llvm::dyn_cast<llvm::ICmpInst>(cond);
  if(cmp == nullptr)
    return false;

  auto* bit = llvm::dyn_cast<llvm::BinaryOperator>(cmp->getOperand(0));
  if((bit == nullptr) || (bit->getOpcode() != llvm::Instruction::And))
    return false;

  auto* mask = llvm::dyn_cast<llvm::ConstantInt>(bit->getOperand(1));
  return (mask != nullptr) &&
    (mask->getZExtValue() == PONY_TUPLE_HAS_TRACED_ELEMENT) &&
    loads_desc_field(compile, bit->getOperand(0), DESC_EMBED_FLAGS);
}

// The descriptor that cond, a test that is_flag_test accepts, reads.
static llvm::Value* flag_test_desc(llvm::Value* cond)
{
  auto* cmp = llvm::cast<llvm::ICmpInst>(cond);
  auto* bit = llvm::cast<llvm::BinaryOperator>(cmp->getOperand(0));
  auto* load = llvm::cast<llvm::LoadInst>(bit->getOperand(0));
  return llvm::cast<llvm::GetElementPtrInst>(load->getPointerOperand())
    ->getPointerOperand();
}

// The number of flag tests in fn that read desc.
static size_t flag_tests_of(compile_t* compile, llvm::Function* fn,
  llvm::Value* desc)
{
  size_t count = 0;

  for(auto& bb : *fn)
  {
    for(auto& inst : bb)
    {
      if(is_flag_test(compile, &inst) && (flag_test_desc(&inst) == desc))
        count++;
    }
  }

  return count;
}

// The defined function in any of the program's modules whose name contains
// part, or nullptr if there is none.
static llvm::Function* defined_function_containing(compile_t* compile,
  const char* part)
{
  for(auto* m : program_modules(compile))
  {
    for(auto& fn : *m)
    {
      if(!fn.isDeclaration() && fn.getName().contains(part))
        return &fn;
    }
  }

  return nullptr;
}

// The calls to ponyint_trace_box in fn.
static std::vector<llvm::CallInst*> trace_box_calls(llvm::Function* fn)
{
  std::vector<llvm::CallInst*> calls;

  for(auto& bb : *fn)
  {
    for(auto& inst : bb)
    {
      auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);

      if((call != nullptr) && (call->getCalledFunction() != nullptr) &&
        (call->getCalledFunction()->getName() == "ponyint_trace_box"))
        calls.push_back(call);
    }
  }

  return calls;
}

// Whether cond is the i1 result of call itself, with no comparison on it.
static bool is_result_of(llvm::Value* cond, llvm::CallInst* call)
{
  return (cond == call) && call->getType()->isIntegerTy(1);
}

// The values that bb's calls to pony_traceknown pass as the object.
static std::vector<llvm::Value*> known_traced(llvm::BasicBlock* bb)
{
  std::vector<llvm::Value*> values;

  for(auto& inst : *bb)
  {
    auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);

    if((call != nullptr) && (call->getCalledFunction() != nullptr) &&
      (call->getCalledFunction()->getName() == "pony_traceknown"))
      values.push_back(call->getArgOperand(1));
  }

  return values;
}

// Checks the box branch that a site builds around call, a call to
// ponyint_trace_box: a box without PONY_TUPLE_HAS_TRACED_ELEMENT gets one
// opaque visit, and a box with it goes to ponyint_trace_box, keyed by the
// TupleWalk function of the site's mode, and has its fields walked inline with
// that mode only when the call returns true.
static void check_site_box(compile_t* compile, llvm::CallInst* call, bool imm)
{
  llvm::BasicBlock* flagged = call->getParent();
  llvm::BasicBlock* box = flagged->getSinglePredecessor();
  ASSERT_NE(box, nullptr);
  auto* test = llvm::dyn_cast<llvm::CondBrInst>(box->getTerminator());
  ASSERT_NE(test, nullptr);
  EXPECT_TRUE(is_flag_test(compile, test->getCondition()));
  EXPECT_EQ(test->getSuccessor(0), flagged);

  EXPECT_TRUE(can_be_function(call->getArgOperand(2),
    imm ? "_TupleWalk.imm" : "_TupleWalk.mut"));
  EXPECT_TRUE(trace_block_modes(flagged).empty());
  auto* br = llvm::dyn_cast<llvm::CondBrInst>(flagged->getTerminator());
  ASSERT_NE(br, nullptr);
  EXPECT_TRUE(is_result_of(br->getCondition(), call));
  llvm::BasicBlock* walk = br->getSuccessor(0);
  llvm::BasicBlock* skip = br->getSuccessor(1);

  // The walk makes no visit of its own and branches to the block the false
  // result goes to.
  EXPECT_TRUE(trace_block_modes(walk).empty());
  bool walks = false;

  for(auto& inst : *walk)
  {
    auto* c = llvm::dyn_cast<llvm::CallInst>(&inst);

    if(c == nullptr)
      continue;

    if(can_be_function(c->getCalledOperand(),
      imm ? "_TupleWalkFields.imm" : "_TupleWalkFields.mut"))
      walks = true;

    EXPECT_FALSE(can_be_function(c->getCalledOperand(),
      "ponyint_trace_tuple"));
  }

  EXPECT_TRUE(walks);
  EXPECT_EQ(walk->getSingleSuccessor(), skip);

  // A box without the flag is only visited, once, as opaque.
  llvm::BasicBlock* visit = test->getSuccessor(1);
  EXPECT_EQ(trace_block_modes(visit), only_opaque);
  EXPECT_EQ(known_traced(visit), std::vector<llvm::Value*>{
    call->getArgOperand(1)});
  EXPECT_EQ(visit->getSingleSuccessor(), skip);
}

// A send whose parameter is plain Any val, or a tuple with a plain Any val
// element, calls TraceTop.imm, and one whose parameter is Any iso calls
// TraceTop.mut, so the send stays one basic block. Other sites, a receiver's
// dispatch and a class field, trace inline with the same code. A site that
// holds a value through Any tag calls TraceTag. TraceTop takes a value whose
// descriptor has a field list for a box. A box without
// PONY_TUPLE_HAS_TRACED_ELEMENT is visited as opaque. A box with it goes to
// ponyint_trace_box, keyed by the TupleWalk function of the site's mode, so
// the immutable and mutable sites have different keys, and its fields are
// walked only when that call returns true.
TEST_F(CodegenTest, PlainAnySendsCallTraceTopOtherSitesTraceInline)
{
  const char* src =
    "class Foo\n"
    "  var x: U8 = 0\n"
    "class Bar\n"
    "class HoldRef\n"
    "  var x: Any ref\n"
    "  new create(x': Any ref) => x = x'\n"
    "actor RecvVal\n"
    "  be take_val(x: Any val) => None\n"
    "  be take_pair(x: (Any val, U64)) => None\n"
    "actor RecvIso\n"
    "  be take_iso(x: Any iso) => None\n"
    "actor RecvTag\n"
    "  be take_tag(x: Any tag) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let v = RecvVal\n"
    "    v.take_val((recover val Foo end, U64(1)))\n"
    "    v.take_pair(((recover val Foo end, U64(1)), U64(2)))\n"
    "    RecvIso.take_iso(recover iso let t: Any ref = (Foo, Bar); t end)\n"
    "    RecvTag.take_tag(Foo)\n"
    "    HoldRef((Foo, Bar))";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  unsigned pony_callconv = compile->callconv;

  auto* sender = find_defined_function_with_prefix(*module, "Main$tag_create");
  ASSERT_NE(sender, nullptr);
  EXPECT_EQ(calls_containing(sender, "_TraceTop.imm", &pony_callconv), 2u);
  EXPECT_EQ(calls_containing(sender, "_TraceTop.mut", &pony_callconv), 1u);
  EXPECT_EQ(calls_containing(sender, "_TupleWalkFields"), 0u);
  EXPECT_EQ(calls_containing(sender, "_TraceTag", &pony_callconv), 1u);

  auto receives = [&](const char* prefix, unsigned imm, unsigned mut)
  {
    SCOPED_TRACE(prefix);
    auto* dispatch = find_defined_function_with_prefix(*module, prefix);
    ASSERT_NE(dispatch, nullptr);
    EXPECT_EQ(calls_containing(dispatch, "_TraceTop"), 0u);
    EXPECT_EQ(calls_containing(dispatch, "_TupleWalkFields.imm"), imm);
    EXPECT_EQ(calls_containing(dispatch, "_TupleWalkFields.mut"), mut);
    auto calls = trace_box_calls(dispatch);
    EXPECT_EQ(calls.size(), imm + mut);

    for(auto* call : calls)
      check_site_box(compile, call, imm > 0);
  };

  receives("RecvVal$Dispatch", 2u, 0u);
  receives("RecvIso$Dispatch", 0u, 1u);

  auto* tag = find_defined_function_with_prefix(*module, "RecvTag$Dispatch");
  ASSERT_NE(tag, nullptr);
  EXPECT_EQ(calls_containing(tag, "_TraceTag", &pony_callconv), 1u);

  auto* field = find_defined_function_with_prefix(*module, "HoldRef$Trace");
  ASSERT_NE(field, nullptr);
  EXPECT_EQ(calls_containing(field, "_TraceTop"), 0u);
  EXPECT_EQ(calls_containing(field, "_TupleWalkFields.mut"), 1u);
  EXPECT_EQ(calls_containing(field, "_TupleWalkFields.imm"), 0u);
  auto field_calls = trace_box_calls(field);
  ASSERT_EQ(field_calls.size(), 1u);
  check_site_box(compile, field_calls[0], false);
  EXPECT_TRUE(trace_box_calls(sender).empty());

  for(const char* name : {"_TraceTop.imm", "_TraceTop.mut"})
  {
    SCOPED_TRACE(name);
    bool imm = (strcmp(name, "_TraceTop.imm") == 0);
    auto* fn = defined_function_containing(compile, name);
    ASSERT_NE(fn, nullptr);
    EXPECT_EQ(fn->getCallingConv(), (unsigned)compile->callconv);

    // A non-null field list leads to the box branch.
    bool field_list_test = false;

    for(auto& bb : *fn)
    {
      auto* br = llvm::dyn_cast<llvm::CondBrInst>(bb.getTerminator());
      if(br == nullptr)
        continue;

      auto* cmp = llvm::dyn_cast<llvm::ICmpInst>(br->getCondition());
      if((cmp != nullptr) &&
        loads_desc_field(compile, cmp->getOperand(0), DESC_FIELDS) &&
        (br->getSuccessor(0)->getName() == "box"))
        field_list_test = true;
    }

    EXPECT_TRUE(field_list_test);

    // The box branch tests the flag. When the flag is set, it passes the
    // function's object argument to ponyint_trace_box.
    llvm::BasicBlock* box = block_named(fn, "box");
    ASSERT_NE(box, nullptr);
    EXPECT_TRUE(trace_block_modes(box).empty());
    auto calls = trace_box_calls(fn);
    ASSERT_EQ(calls.size(), 1u);
    EXPECT_EQ(calls[0]->getArgOperand(1), fn->getArg(1));
    EXPECT_EQ(calls[0]->getParent()->getSinglePredecessor(), box);
    check_site_box(compile, calls[0], imm);
    EXPECT_EQ(calls[0]->getParent()->getTerminator()->getSuccessor(1),
      block_named(fn, "done"));

    // Any other object goes to the runtime with the site's mode.
    llvm::BasicBlock* object = block_named(fn, "object");
    ASSERT_NE(object, nullptr);
    EXPECT_EQ(trace_block_modes(object), imm ? only_immutable : only_mutable);
  }
}

// The fewest and the most visits of value as opaque, through pony_traceknown,
// pony_traceunknown, their routed forms or ponyint_trace_tuple, along the
// paths from start to a return. A path that ends at an unreachable
// instruction, a trap, doesn't count. The function must have no loops.
static std::pair<size_t, size_t> opaque_visits_from(llvm::BasicBlock* start,
  llvm::Value* value)
{
  using range = std::pair<size_t, size_t>;
  const range none{SIZE_MAX, 0};
  std::map<llvm::BasicBlock*, range> found;
  std::set<llvm::BasicBlock*> active;

  std::function<range(llvm::BasicBlock*)> from =
    [&](llvm::BasicBlock* bb) -> range
  {
    auto it = found.find(bb);

    if(it != found.end())
      return it->second;

    if(!active.insert(bb).second)
    {
      ADD_FAILURE() << bb->getParent()->getName().str() << " has a loop";
      return none;
    }

    size_t here = 0;

    for(auto& inst : *bb)
    {
      auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
      if((call == nullptr) || (call->getCalledFunction() == nullptr) ||
        (call->arg_size() < 2) || (call->getArgOperand(1) != value))
        continue;

      auto name = call->getCalledFunction()->getName();
      int arg = -1;

      if((name == "pony_traceknown") || (name == "pony_traceknown_routed"))
        arg = 3;
      else if((name == "pony_traceunknown") ||
        (name == "pony_traceunknown_routed"))
        arg = 2;
      else if(name == "ponyint_trace_tuple")
        here++;

      if(arg < 0)
        continue;

      auto* mode = llvm::dyn_cast<llvm::ConstantInt>(call->getArgOperand(arg));
      if((mode != nullptr) && (mode->getZExtValue() == PONY_TRACE_OPAQUE))
        here++;
    }

    range result = none;

    if(llvm::isa<llvm::ReturnInst>(bb->getTerminator()))
      result = {0, 0};

    for(llvm::BasicBlock* next : llvm::successors(bb))
    {
      range after = from(next);
      result.first = std::min(result.first, after.first);
      result.second = std::max(result.second, after.second);
    }

    if(result != none)
      result = {result.first + here, result.second + here};

    active.erase(bb);
    found[bb] = result;
    return result;
  };

  return from(start);
}

static const std::pair<size_t, size_t> no_visit{0, 0};
static const std::pair<size_t, size_t> one_visit{1, 1};

// The number of calls, in the blocks reachable from start, to the function
// named name with an object argument other than value.
static size_t calls_on_others_from(llvm::BasicBlock* start,
  llvm::StringRef name, llvm::Value* value)
{
  std::set<llvm::BasicBlock*> seen;
  std::vector<llvm::BasicBlock*> pending{start};
  size_t count = 0;

  while(!pending.empty())
  {
    llvm::BasicBlock* bb = pending.back();
    pending.pop_back();

    if(!seen.insert(bb).second)
      continue;

    for(auto& inst : *bb)
    {
      auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);

      if((call != nullptr) && (call->getCalledFunction() != nullptr) &&
        (call->getCalledFunction()->getName() == name) &&
        (call->getArgOperand(1) != value))
        count++;
    }

    for(llvm::BasicBlock* next : llvm::successors(bb))
      pending.push_back(next);
  }

  return count;
}

// Checks a holder trace function that can hold a box with
// PONY_TUPLE_HAS_TRACED_ELEMENT. Its box branch tests the flag. A box with the
// flag goes to ponyint_trace_box, keyed by the holder function. That call
// visits the box. On false the function skips the element code, and on true
// the element code runs with no other visit of the holder's own box. A box
// without the flag gets one opaque visit before the same element code. The
// element code's walk test uses the result of the box branch's flag test and
// doesn't test the flag again.
static void check_holder_box(compile_t* compile, llvm::Function* fn,
  const char* holder)
{
  SCOPED_TRACE(holder);
  ASSERT_NE(fn, nullptr);
  llvm::Value* value = fn->getArg(1);
  auto calls = trace_box_calls(fn);
  ASSERT_EQ(calls.size(), 1u);
  llvm::CallInst* call = calls[0];
  EXPECT_EQ(call->getArgOperand(1), value);
  EXPECT_EQ(call->getArgOperand(2), fn);

  llvm::BasicBlock* box = block_named(fn, "box");
  ASSERT_NE(box, nullptr);
  auto* test = llvm::dyn_cast<llvm::CondBrInst>(box->getTerminator());
  ASSERT_NE(test, nullptr);
  EXPECT_TRUE(is_flag_test(compile, test->getCondition()));
  EXPECT_EQ(test->getSuccessor(0), call->getParent());

  auto* br = llvm::dyn_cast<llvm::CondBrInst>(
    call->getParent()->getTerminator());
  ASSERT_NE(br, nullptr);
  EXPECT_TRUE(is_result_of(br->getCondition(), call));
  llvm::BasicBlock* elements = br->getSuccessor(0);
  llvm::BasicBlock* skip = br->getSuccessor(1);
  EXPECT_TRUE(llvm::isa<llvm::ReturnInst>(skip->getTerminator()));
  EXPECT_EQ(opaque_visits_from(call->getParent(), value), no_visit);

  // The element code does something with the box.
  EXPECT_NE(elements, skip);
  EXPECT_FALSE(llvm::isa<llvm::ReturnInst>(elements->getTerminator()));

  llvm::BasicBlock* unflagged = test->getSuccessor(1);
  EXPECT_EQ(opaque_visits_from(unflagged, value), one_visit);
  EXPECT_EQ(trace_block_modes(unflagged), only_opaque);
  EXPECT_EQ(unflagged->getSingleSuccessor(), elements);

  // The element code starts with an i1 phi that is true from the flagged
  // block and false from the unflagged block, and its walk test branches on
  // that phi. The function tests its own box's flag only in the box branch.
  llvm::PHINode* traced = nullptr;

  for(auto& phi : elements->phis())
  {
    if(phi.getType()->isIntegerTy(1))
    {
      EXPECT_EQ(traced, nullptr);
      traced = &phi;
    }
  }

  ASSERT_NE(traced, nullptr);
  int from_flagged = traced->getBasicBlockIndex(call->getParent());
  int from_unflagged = traced->getBasicBlockIndex(unflagged);
  ASSERT_GE(from_flagged, 0);
  ASSERT_GE(from_unflagged, 0);
  auto* on_flagged = llvm::dyn_cast<llvm::ConstantInt>(
    traced->getIncomingValue(from_flagged));
  auto* on_unflagged = llvm::dyn_cast<llvm::ConstantInt>(
    traced->getIncomingValue(from_unflagged));
  EXPECT_TRUE((on_flagged != nullptr) && on_flagged->isOne());
  EXPECT_TRUE((on_unflagged != nullptr) && on_unflagged->isZero());

  size_t walk_tests = 0;

  for(llvm::User* user : traced->users())
  {
    auto* walk = llvm::dyn_cast<llvm::CondBrInst>(user);
    if((walk != nullptr) && (walk->getCondition() == traced))
      walk_tests++;
  }

  EXPECT_GE(walk_tests, 1u);
  EXPECT_EQ(flag_tests_of(compile, fn, flag_test_desc(test->getCondition())),
    1u);
}

// A holder trace function that can hold a box with a traced element keys
// ponyint_trace_box with its own address, and skips its element code when the
// call returns false. Its element code makes no visit of the holder's own box
// on any of three paths: a matched tuple member (HoldTuple), an Any val member
// (HoldVal) and a live tag interface member (HoldTag, whose other member is a
// \nosupertype\ class, so the union doesn't fold into Any tag). A box nested
// in the holder's box keeps its own visit or walk through the runtime
// (HoldNested).
TEST_F(CodegenTest, TraceHolderKeysBoxCacheWithItsOwnAddress)
{
  const char* src =
    "class Foo\n"
    "  var x: U8 = 0\n"
    "class Bar\n"
    "class HoldTuple\n"
    "  var x: ((Foo ref, U8) | Bar ref)\n"
    "  new create(x': ((Foo ref, U8) | Bar ref)) => x = x'\n"
    "class HoldVal\n"
    "  var x: (Any val | Bar ref)\n"
    "  new create(x': (Any val | Bar ref)) => x = x'\n"
    "class \\nosupertype\\ NoSup\n"
    "class HoldTag\n"
    "  var x: (Any tag | NoSup ref)\n"
    "  new create(x': (Any tag | NoSup ref)) => x = x'\n"
    "class HoldNested\n"
    "  var x: ((Any val, U8) | Bar ref)\n"
    "  new create(x': ((Any val, U8) | Bar ref)) => x = x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    HoldTuple((Foo, U8(1))); HoldTuple(Bar)\n"
    "    HoldVal((recover val Foo end, U8(1))); HoldVal(Bar)\n"
    "    HoldTag((Foo, U8(1))); HoldTag(NoSup)\n"
    "    let inner: Any val = (recover val Foo end, (U8(2), U8(3)))\n"
    "    HoldNested((inner, U8(4))); HoldNested(Bar)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* tuple = only_holder_trace(*module, "HoldTuple$Trace");
  auto* val = only_holder_trace(*module, "HoldVal$Trace");
  auto* tag = only_holder_trace(*module, "HoldTag$Trace");
  auto* nested = only_holder_trace(*module, "HoldNested$Trace");

  check_holder_box(compile, tuple, "HoldTuple");
  check_holder_box(compile, val, "HoldVal");
  check_holder_box(compile, tag, "HoldTag");
  check_holder_box(compile, nested, "HoldNested");

  // Each holder's element code takes the path named above for it: a tuple
  // match (elements), an Any val member (no_tuple) or a tag member (opaque).
  ASSERT_NE(tuple, nullptr);
  ASSERT_NE(val, nullptr);
  ASSERT_NE(tag, nullptr);
  ASSERT_NE(nested, nullptr);
  EXPECT_NE(block_named(tuple, "elements"), nullptr);
  EXPECT_NE(block_named(val, "no_tuple"), nullptr);
  EXPECT_NE(block_named(tag, "opaque"), nullptr);

  // The nested box is walked through the runtime when it has a traced
  // element, and visited as opaque when it doesn't.
  llvm::BasicBlock* elements = block_named(nested, "box_elements");
  ASSERT_NE(elements, nullptr);
  EXPECT_GE(calls_on_others_from(elements, "ponyint_trace_tuple",
    nested->getArg(1)), 1u);
  llvm::BasicBlock* visit = block_named(nested, "visit_nested");
  ASSERT_NE(visit, nullptr);
  EXPECT_EQ(trace_block_modes(visit), only_opaque);
  auto visited = known_traced(visit);
  ASSERT_EQ(visited.size(), 1u);
  EXPECT_NE(visited[0], nested->getArg(1));
}

// A holder trace function that can hold only boxes with no traced element
// visits its box once, as opaque, on every path through its box branch, and
// doesn't call ponyint_trace_box. Reach can leave out a type the holder holds,
// so each walk of the holder's own box in its element code tests the box's
// descriptor for PONY_TUPLE_HAS_TRACED_ELEMENT at run time. Hold$Trace walks
// the box when the box's type isn't Hold's (U8, U8) member type, and
// HoldVal$Trace walks the box through HoldVal's Any val member.
TEST_F(CodegenTest, TraceHolderOfUntracedBoxesVisitsOnceAndTestsTheFlag)
{
  const char* src =
    "class Foo\n"
    "  var x: U8 = 0\n"
    "class Hold\n"
    "  var x: ((U8, U8) | Foo ref)\n"
    "  new create(x': ((U8, U8) | Foo ref)) => x = x'\n"
    "class HoldVal\n"
    "  var x: (Any val | Foo ref)\n"
    "  new create(x': (Any val | Foo ref)) => x = x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Hold((U8(1), U8(2))); Hold(Foo)\n"
    "    HoldVal((U8(1), U8(2))); HoldVal(Foo)";

  TEST_COMPILE(src);

  for(const char* holder : {"Hold$Trace", "HoldVal$Trace"})
  {
    SCOPED_TRACE(holder);
    auto* fn = only_holder_trace(*llvm::unwrap(compile->module), holder);
    ASSERT_NE(fn, nullptr);
    EXPECT_TRUE(trace_box_calls(fn).empty());
    llvm::BasicBlock* box = block_named(fn, "box");
    ASSERT_NE(box, nullptr);
    EXPECT_EQ(opaque_visits_from(box, fn->getArg(1)), one_visit);

    size_t walks = 0;

    for(auto& bb : *fn)
    {
      for(auto& inst : bb)
      {
        auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);

        if((call == nullptr) || !(can_be_function(call->getCalledOperand(),
          "_TupleWalkFields.opaque") ||
          can_be_function(call->getCalledOperand(), "_TupleWalkFields.imm") ||
          can_be_function(call->getCalledOperand(), "_TupleWalkFields.mut")))
          continue;

        // A walk of the holder's own box: its descriptor is the one loaded
        // from the holder's value.
        llvm::Value* desc = call->getArgOperand(2);
        auto* load = llvm::dyn_cast<llvm::LoadInst>(desc);
        ASSERT_NE(load, nullptr);
        auto* gep = llvm::dyn_cast<llvm::GetElementPtrInst>(
          load->getPointerOperand());
        ASSERT_NE(gep, nullptr);
        ASSERT_EQ(gep->getPointerOperand(), fn->getArg(1));
        walks++;

        llvm::BasicBlock* pred = bb.getSinglePredecessor();
        ASSERT_NE(pred, nullptr);
        auto* test = llvm::dyn_cast<llvm::CondBrInst>(pred->getTerminator());
        ASSERT_NE(test, nullptr);
        EXPECT_EQ(test->getSuccessor(0), &bb);
        ASSERT_TRUE(is_flag_test(compile, test->getCondition()));
        EXPECT_EQ(flag_test_desc(test->getCondition()), desc);
      }
    }

    EXPECT_GE(walks, 1u);
  }
}

// Every TraceAs and TraceTag function walks a box through ponyint_trace_tuple,
// so a box reached many times in one trace isn't walked each time. Each one
// tests the descriptor's PONY_TUPLE_HAS_TRACED_ELEMENT first, and visits a box
// without a traced element only as opaque.
TEST_F(CodegenTest, TraceAsAndTraceTagWalkThroughTheRuntime)
{
  const char* src =
    "class Foo\n"
    "  var x: U8 = 0\n"
    "class Bar\n"
    "actor Recv\n"
    "  be take_val(x: Any val) => None\n"
    "  be take_iso(x: Any iso) => None\n"
    "  be take_tag(x: Any tag) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let r = Recv\n"
    "    let inner: Any val = (recover val Foo end, U64(1))\n"
    "    r.take_val((inner, U64(2)))\n"
    "    r.take_iso(recover iso\n"
    "      let i: Any ref = (Foo, Bar)\n"
    "      let t: Any ref = (i, Bar)\n"
    "      t\n"
    "    end)\n"
    "    r.take_tag((Foo, U64(3)))";

  TEST_COMPILE(src);

  std::set<std::string> names;

  for(auto* m : program_modules(compile))
  {
    for(auto& fn : *m)
    {
      if(fn.isDeclaration() || !(fn.getName().contains("_TraceAs") ||
        fn.getName().contains("_TraceTag")))
        continue;

      SCOPED_TRACE(fn.getName().str());
      names.insert(fn.getName().str());
      EXPECT_EQ(calls_containing(&fn, "ponyint_trace_tuple"), 1u);

      // A box with a traced element goes to the runtime's walk, and any other
      // box is only visited, as opaque.
      llvm::CondBrInst* flag = nullptr;

      for(auto& bb : fn)
      {
        auto* br = llvm::dyn_cast<llvm::CondBrInst>(bb.getTerminator());

        if((br != nullptr) && is_flag_test(compile, br->getCondition()))
          flag = br;
      }

      ASSERT_NE(flag, nullptr);
      bool walks = false;

      for(auto& inst : *flag->getSuccessor(0))
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);

        if((call != nullptr) && (call->getCalledFunction() != nullptr) &&
          (call->getCalledFunction()->getName() == "ponyint_trace_tuple"))
          walks = true;
      }

      EXPECT_TRUE(walks);
      EXPECT_EQ(trace_block_modes(flag->getSuccessor(1)), only_opaque);
    }
  }

  // The walks call the routed TraceAs functions.
  auto found = [&](const char* suffix)
  {
    for(auto& name : names)
    {
      if(llvm::StringRef(name).ends_with(suffix))
        return true;
    }

    return false;
  };

  EXPECT_TRUE(found("_TraceAsRouted.imm"));
  EXPECT_TRUE(found("_TraceAsRouted.mut"));
  EXPECT_TRUE(found("_TraceTag.opaque"));
}

// A holder level walks a value that no tuple member holds with a mode known at
// compile time when every interface member that isn't tag has the same
// capability mask. Such a level calls that mode's walks, and no select chooses
// them. The members agree at HoldOne's level, which has one non-tag member.
// They agree at HoldTwo's nested level, whose members are E1 val and Any val.
// They agree at HoldTagVal's nested level, whose members are Any tag and Any
// val; there the level walks the value as opaque first when the tag member is
// live. The members differ at HoldDiffer's level, and at HoldNested's nested
// level for the tuple's Any val element, whose members are that Any val and
// the Any iso. A select chooses the walk at those levels.
TEST_F(CodegenTest, TraceHolderWalkModeIsConstantWhenMembersAgree)
{
  const char* src =
    "interface E1\n"
    "class Foo\n"
    "class HoldOne\n"
    "  var x: (Any val | Foo ref)\n"
    "  new create(x': (Any val | Foo ref)) => x = x'\n"
    "class HoldTwo\n"
    "  var x: ((E1 val, U8) | (Any val, U16))\n"
    "  new create(x': ((E1 val, U8) | (Any val, U16))) => x = x'\n"
    "class HoldTagVal\n"
    "  var x: ((Any tag, U8) | (Any val, U16))\n"
    "  new create(x': ((Any tag, U8) | (Any val, U16))) => x = x'\n"
    "class HoldDiffer\n"
    "  var x: (Any val | Any ref)\n"
    "  new create(x': (Any val | Any ref)) => x = x'\n"
    "class HoldNested\n"
    "  var x: (Any iso | (Any val, U8))\n"
    "  new create(x': (Any iso | (Any val, U8))) => x = consume x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let inner: Any val = (recover val Foo end, U64(1))\n"
    "    HoldOne(inner); HoldOne(Foo)\n"
    "    HoldTwo((inner, U8(1))); HoldTwo((inner, U16(2)))\n"
    "    HoldTagVal((inner, U8(1))); HoldTagVal((inner, U16(2)))\n"
    "    HoldDiffer(inner)\n"
    "    HoldNested((inner, U8(1)))";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);

  auto uses = [&](const char* name)
  {
    auto* fn = only_holder_trace(*module, name);
    EXPECT_NE(fn, nullptr) << name;
    return (fn == nullptr) ? walk_uses_t{} : walk_uses(fn);
  };

  walk_uses_t one = uses("HoldOne$Trace");
  EXPECT_EQ(one.selects, 0u);
  EXPECT_EQ(one.fixed, std::set<std::string>{"_TupleWalkFields.imm"});

  // The nested level passes the immutable walk to ponyint_trace_tuple for a
  // boxed tuple and calls the immutable fields walk for an inline one.
  for(const char* name : {"HoldTwo$Trace", "HoldTagVal$Trace"})
  {
    SCOPED_TRACE(name);
    walk_uses_t nested = uses(name);
    EXPECT_EQ(nested.selects, 0u);
    EXPECT_EQ(nested.fixed.count("_TupleWalk.imm"), 1u);
    EXPECT_EQ(nested.fixed.count("_TupleWalkFields.imm"), 1u);
  }

  EXPECT_GE(uses("HoldDiffer$Trace").selects, 1u);

  // The top level, and the nested level for the tuple's U8 element, have only
  // the Any iso as an interface member, so they call the mutable walk with no
  // select. The nested level for the Any val element has the select.
  walk_uses_t iso = uses("HoldNested$Trace");
  EXPECT_GE(iso.selects, 1u);
  EXPECT_EQ(iso.fixed.count("_TupleWalkFields.mut"), 1u);

  // A level with a constant mode still tests at run time whether any member
  // holds the value, and traps in a debug build when none does. A level with
  // no interface member, such as HoldTwo's top level, traps on its no-tuple
  // path without a test. No level drops the trap.
  for(const char* name : {"HoldOne$Trace", "HoldTwo$Trace",
    "HoldTagVal$Trace"})
  {
    SCOPED_TRACE(name);
    auto* fn = only_holder_trace(*module, name);
    ASSERT_NE(fn, nullptr);
    size_t traps = 0;
    size_t tested = 0;

    for(auto& bb : *fn)
    {
      if(!bb.getName().starts_with("unheld"))
        continue;

      traps++;
      llvm::BasicBlock* pred = bb.getSinglePredecessor();
      ASSERT_NE(pred, nullptr) << bb.getName().str();
      auto* br = llvm::dyn_cast<llvm::CondBrInst>(pred->getTerminator());
      ASSERT_NE(br, nullptr) << bb.getName().str();
      auto* k = llvm::dyn_cast<llvm::Constant>(br->getCondition());

      if(k == nullptr)
        tested++;
      else
        EXPECT_TRUE(k->isOneValue()) << bb.getName().str();
    }

    EXPECT_GE(traps, 1u);
    EXPECT_GE(tested, 1u);
  }
}

// The definition of the walk named name, such as "_TupleWalkFields.imm", in
// any of the program's modules.
static llvm::Function* walk_definition(compile_t* compile,
  llvm::StringRef name)
{
  for(auto* m : program_modules(compile))
  {
    for(auto& fn : *m)
    {
      if(!fn.isDeclaration() && fn.getName().ends_with(name))
        return &fn;
    }
  }

  return nullptr;
}

// The calls in bb to functions other than LLVM intrinsics.
static std::vector<llvm::CallInst*> block_calls(llvm::BasicBlock* bb)
{
  std::vector<llvm::CallInst*> calls;

  for(auto& inst : *bb)
  {
    auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);

    if((call != nullptr) && ((call->getCalledFunction() == nullptr) ||
      !call->getCalledFunction()->isIntrinsic()))
      calls.push_back(call);
  }

  return calls;
}

// The name of the global that value is, or "".
static std::string global_name(llvm::Value* value)
{
  auto* g = llvm::dyn_cast<llvm::GlobalValue>(value->stripPointerCasts());
  return (g == nullptr) ? std::string() : g->getName().str();
}

// TupleWalkFields.<mode> first switches on the descriptor's type id, with a
// case for each tuple type that a walk can receive: one with a traced element,
// which an interface can hold. Each case traces the tuple's elements with the
// function's mode and returns. It traces an object element with
// pony_traceknown and the element's descriptor, or with pony_traceknown_routed
// for a type that can share an address (C, embedded at the start of S). It
// traces an abstract element through the routed TraceAs function for the
// mode, which is TraceTagRouted for the opaque mode. It traces an actor element
// with pony_traceknown, the actor's descriptor and the function's mode. It
// traces the elements of an inline tuple element in the case itself, at that
// element's position in the tuple. A machine word, a primitive such as None,
// and an inline tuple with no traced element get no trace. A tuple with no
// traced element has no case. Neither has a tuple with a Pointer or
// NullablePointer element, which no interface can hold.
TEST_F(CodegenTest, TupleWalkFieldsHasACaseForEachTupleTypeAWalkReceives)
{
  const char* src =
    "class Foo\n"
    "class C\n"
    "  var x: U64 = 1\n"
    "struct S\n"
    "  embed c: C = C\n"
    "  var d: U64 = 3\n"
    "class HoldVal\n"
    "  var x: Any val\n"
    "  new create(x': Any val) => x = x'\n"
    "class HoldBox\n"
    "  var x: Any box\n"
    "  new create(x': Any box) => x = x'\n"
    "class HoldTag\n"
    "  var x: Any tag\n"
    "  new create(x': Any tag) => x = x'\n"
    "class HoldPointer\n"
    "  var x: ((Foo val, Pointer[U8] val) | None)\n"
    "  new create(x': ((Foo val, Pointer[U8] val) | None)) => x = x'\n"
    "class HoldNullable\n"
    "  var x: ((Foo val, NullablePointer[S] val) | None)\n"
    "  new create(x': ((Foo val, NullablePointer[S] val) | None)) =>\n"
    "    x = x'\n"
    "actor Act\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let s = S\n"
    "    let foo: Foo val = recover val Foo end\n"
    "    let any: Any val = foo\n"
    "    HoldVal((foo, U64(1))); HoldVal((recover val C end, U64(2)))\n"
    "    HoldVal((any, U8(3))); HoldVal(((foo, U8(4)), U16(5)))\n"
    "    HoldVal((U16(8), (foo, U8(9)))); HoldTag((Act, U64(10)))\n"
    "    HoldVal(((None, U8(6)), foo)); HoldVal((None, foo))\n"
    "    HoldVal((U8(6), U16(7)))\n"
    "    HoldBox((foo, U64(1))); HoldTag((foo, U64(1)))\n"
    "    HoldPointer((foo, recover val Pointer[U8] end))\n"
    "    HoldNullable((foo, recover val NullablePointer[S].none() end))";

  TEST_COMPILE(src);

  auto id = [&](const char* name) -> uint64_t
  {
    reach_type_t* t = reach_type_name(compile->reach, name, &opt);
    EXPECT_NE(t, nullptr) << name;
    return (t == nullptr) ? UINT64_MAX : t->type_id;
  };

  struct walk_mode_t
  {
    const char* walk;
    uint64_t mode;
    const char* trace_as;
  };

  const walk_mode_t modes[] = {
    {"_TupleWalkFields.mut", PONY_TRACE_MUTABLE, "_TraceAsRouted.mut"},
    {"_TupleWalkFields.imm", PONY_TRACE_IMMUTABLE, "_TraceAsRouted.imm"},
    {"_TupleWalkFields.opaque", PONY_TRACE_OPAQUE, "_TraceTagRouted.opaque"}};

  for(const walk_mode_t& m : modes)
  {
    SCOPED_TRACE(m.walk);
    llvm::Function* fn = walk_definition(compile, m.walk);
    ASSERT_NE(fn, nullptr);
    auto* sw = llvm::dyn_cast<llvm::SwitchInst>(
      fn->getEntryBlock().getTerminator());
    ASSERT_NE(sw, nullptr);

    for(auto& k : sw->cases())
    {
      EXPECT_TRUE(llvm::isa<llvm::ReturnInst>(
        k.getCaseSuccessor()->getTerminator()))
        << "type id " << k.getCaseValue()->getZExtValue();
    }

    auto case_calls = [&](const char* tuple)
    {
      llvm::BasicBlock* bb = switch_target(sw, id(tuple));
      EXPECT_NE(bb, sw->getDefaultDest()) << tuple;
      return (bb == sw->getDefaultDest()) ?
        std::vector<llvm::CallInst*>{} : block_calls(bb);
    };

    auto expect_trace = [&](const char* tuple, const char* runtime_fn,
      const char* desc)
    {
      SCOPED_TRACE(tuple);
      auto calls = case_calls(tuple);
      ASSERT_EQ(calls.size(), 1u);
      ASSERT_NE(calls[0]->getCalledFunction(), nullptr);
      ASSERT_EQ(calls[0]->getCalledFunction()->getName(), runtime_fn);
      EXPECT_EQ(global_name(calls[0]->getArgOperand(2)), desc);
      auto* mode = llvm::dyn_cast<llvm::ConstantInt>(
        calls[0]->getArgOperand(3));
      ASSERT_NE(mode, nullptr);
      EXPECT_EQ(mode->getZExtValue(), m.mode);
    };

    // Foo's element, with nothing for the U64.
    expect_trace("t2_Foo_val_U64_val", "pony_traceknown", "Foo$Desc");
    expect_trace("t2_C_val_U64_val", "pony_traceknown_routed", "C$Desc");

    // The inline tuple's Foo, traced in the case, with no call to a walk.
    expect_trace("t2_t2_Foo_val_U8_val_U16_val", "pony_traceknown",
      "Foo$Desc");

    // The inline tuple at element 1: Foo's trace loads element 0 of the inline
    // tuple, which is element 1 of the tuple the walk receives.
    {
      SCOPED_TRACE("inline tuple at element 1");
      auto calls = case_calls("t2_U16_val_t2_Foo_val_U8_val");
      ASSERT_EQ(calls.size(), 1u);
      ASSERT_NE(calls[0]->getCalledFunction(), nullptr);
      ASSERT_EQ(calls[0]->getCalledFunction()->getName(), "pony_traceknown");
      EXPECT_EQ(global_name(calls[0]->getArgOperand(2)), "Foo$Desc");
      auto* load = llvm::dyn_cast<llvm::LoadInst>(calls[0]->getArgOperand(1));
      ASSERT_NE(load, nullptr);
      auto* inner = llvm::dyn_cast<llvm::GetElementPtrInst>(
        load->getPointerOperand());
      ASSERT_NE(inner, nullptr);
      auto* outer = llvm::dyn_cast<llvm::GetElementPtrInst>(
        inner->getPointerOperand());
      ASSERT_NE(outer, nullptr);
      EXPECT_EQ(outer->getPointerOperand(), fn->getArg(1));

      // The last index of a struct GEP is the element's position.
      auto element = [](llvm::GetElementPtrInst* gep) -> uint64_t
      {
        auto* k = llvm::dyn_cast<llvm::ConstantInt>(
          gep->getOperand(gep->getNumOperands() - 1));
        return (k == nullptr) ? UINT64_MAX : k->getZExtValue();
      };

      EXPECT_EQ(element(outer), 1u);
      EXPECT_EQ(element(inner), 0u);
    }

    // The actor's element, traced with its descriptor and the walk's mode.
    expect_trace("t2_Act_tag_U64_val", "pony_traceknown", "Act$Desc");

    // Foo's element only: nothing for an inline tuple with no traced element
    // or for None.
    expect_trace("t2_t2_None_val_U8_val_Foo_val", "pony_traceknown",
      "Foo$Desc");
    expect_trace("t2_None_val_Foo_val", "pony_traceknown", "Foo$Desc");

    {
      SCOPED_TRACE("abstract element");
      auto calls = case_calls("t2_Any_val_U8_val");
      ASSERT_EQ(calls.size(), 1u);
      ASSERT_NE(calls[0]->getCalledFunction(), nullptr);
      EXPECT_TRUE(calls[0]->getCalledFunction()->getName().ends_with(
        m.trace_as)) << calls[0]->getCalledFunction()->getName().str();
    }

    for(const char* tuple : {"t2_U8_val_U16_val",
      "t2_Foo_val_Pointer_U8_val_val", "t2_Foo_val_NullablePointer_S_ref_val"})
    {
      EXPECT_EQ(switch_target(sw, id(tuple)), sw->getDefaultDest()) << tuple;
    }
  }
}

// In a program that reaches no interface that is a supertype of a tuple type,
// TupleWalkFields.<mode> has no case for that type, even when it has a traced
// element.
TEST_F(CodegenTest, TupleWalkFieldsHasNoCaseForATupleNoInterfaceHolds)
{
  const char* src =
    "class Foo\n"
    "class Hold\n"
    "  var x: ((Foo val, U32) | None)\n"
    "  new create(x': ((Foo val, U32) | None)) => x = x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Hold((recover val Foo end, U32(1)))";

  TEST_COMPILE(src);

  reach_type_t* t = reach_type_name(compile->reach, "t2_Foo_val_U32_val",
    &opt);
  ASSERT_NE(t, nullptr);
  EXPECT_NE(((compile_type_t*)t->c_type)->embed_flags &
    PONY_TUPLE_HAS_TRACED_ELEMENT, 0);

  // The premise: no interface that the program reaches is a supertype of the
  // tuple.
  size_t i = HASHMAP_BEGIN;
  reach_type_t* iface;

  while((iface = reach_types_next(&compile->reach->types, &i)) != NULL)
  {
    if(iface->underlying == TK_INTERFACE)
      ASSERT_FALSE(is_subtype(t->ast, iface->ast, NULL, &opt)) << iface->name;
  }

  // The holder's no-tuple path, which no value reaches, calls the opaque walk.
  llvm::Function* fn = walk_definition(compile, "_TupleWalkFields.opaque");
  ASSERT_NE(fn, nullptr);
  auto* sw = llvm::dyn_cast<llvm::SwitchInst>(
    fn->getEntryBlock().getTerminator());

  if(sw != nullptr)
    EXPECT_EQ(switch_target(sw, t->type_id), sw->getDefaultDest());
}

// Tuple types that differ only in their elements' capabilities, here
// (Foo val, U64) and (Foo ref, U64), share one case in TupleWalkFields.<mode>.
// A tuple type with other elements, (Bar val, U64), has a case of its own.
TEST_F(CodegenTest, TupleWalkFieldsSharesACaseAmongCapabilityVariants)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "class HoldVal\n"
    "  var x: Any val\n"
    "  new create(x': Any val) => x = x'\n"
    "class HoldBox\n"
    "  var x: Any box\n"
    "  new create(x': Any box) => x = x'\n"
    "class HoldTag\n"
    "  var x: Any tag\n"
    "  new create(x': Any tag) => x = x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let foo: Foo ref = Foo\n"
    "    HoldVal((recover val Foo end, U64(1)))\n"
    "    HoldBox((foo, U64(2)))\n"
    "    HoldVal((recover val Bar end, U64(3)))\n"
    "    HoldTag((recover val Bar end, U64(4)))";

  TEST_COMPILE(src);

  auto id = [&](const char* name) -> uint64_t
  {
    reach_type_t* t = reach_type_name(compile->reach, name, &opt);
    EXPECT_NE(t, nullptr) << name;
    return (t == nullptr) ? UINT64_MAX : t->type_id;
  };

  for(const char* walk : {"_TupleWalkFields.mut", "_TupleWalkFields.imm",
    "_TupleWalkFields.opaque"})
  {
    SCOPED_TRACE(walk);
    llvm::Function* fn = walk_definition(compile, walk);
    ASSERT_NE(fn, nullptr);
    auto* sw = llvm::dyn_cast<llvm::SwitchInst>(
      fn->getEntryBlock().getTerminator());
    ASSERT_NE(sw, nullptr);

    llvm::BasicBlock* foo_val = switch_target(sw, id("t2_Foo_val_U64_val"));
    llvm::BasicBlock* foo_ref = switch_target(sw, id("t2_Foo_ref_U64_val"));
    llvm::BasicBlock* bar_val = switch_target(sw, id("t2_Bar_val_U64_val"));
    EXPECT_NE(foo_val, sw->getDefaultDest());
    EXPECT_EQ(foo_ref, foo_val);
    EXPECT_NE(bar_val, sw->getDefaultDest());
    EXPECT_NE(bar_val, foo_val);
  }
}

// When more tuple types than GENTRACE_TUPLE_WALK_CASES, each with different
// element types, can reach a walk, TupleWalkFields.<mode> has a case for
// GENTRACE_TUPLE_WALK_CASES of them, those with the lowest type ids. A tuple
// type with a higher type id goes to the switch's default, the loop over the
// field list. A capability variant of a type with a case shares that case,
// even when its type id is above that of a type that goes to the default.
static_assert(GENTRACE_TUPLE_WALK_CASES < 80,
  "the full program codegen-trace-gc-more-tuple-types-than-walk-cases needs "
  "more than GENTRACE_TUPLE_WALK_CASES tuple types; it has 80");

TEST_F(CodegenTest, TupleWalkFieldsHasCasesForTheLowestTypeIdsUpToTheCap)
{
  const size_t count = GENTRACE_TUPLE_WALK_CASES + 8;
  std::string src =
    "class HoldVal\n"
    "  var x: Any val\n"
    "  new create(x': Any val) => x = x'\n"
    "class HoldBox\n"
    "  var x: Any box\n"
    "  new create(x': Any box) => x = x'\n"
    "class HoldTag\n"
    "  var x: Any tag\n"
    "  new create(x': Any tag) => x = x'\n";

  for(size_t k = 0; k < count; k++)
    src += "class C" + std::to_string(k) + "\n";

  // A capability variant of the last Ck tuple type. Reach visits the
  // expressions here from last to first, so the variant comes first: it gets
  // the highest type id, and the last Ck tuple type gets the lowest. The
  // premise checks below fail if that order changes.
  std::string last = "C" + std::to_string(count - 1);
  src += "actor Main\n  new create(env: Env) =>\n"
    "    let v: " + last + " ref = " + last + "\n"
    "    HoldBox((v, U64(0)))\n"
    "    HoldBox((recover val C0 end, U64(0)))\n"
    "    HoldTag((recover val C0 end, U64(0)))\n";

  for(size_t k = 0; k < count; k++)
  {
    src += "    HoldVal((recover val C" + std::to_string(k) +
      " end, U64(" + std::to_string(k) + ")))\n";
  }

  TEST_COMPILE(src.c_str());

  reach_type_t* variant = reach_type_name(compile->reach,
    ("t2_" + last + "_ref_U64_val").c_str(), &opt);
  ASSERT_NE(variant, nullptr);

  std::vector<uint64_t> ids;

  for(size_t k = 0; k < count; k++)
  {
    std::string name = "t2_C" + std::to_string(k) + "_val_U64_val";
    reach_type_t* t = reach_type_name(compile->reach, name.c_str(), &opt);
    ASSERT_NE(t, nullptr) << name;
    ids.push_back(t->type_id);
  }

  for(const char* walk : {"_TupleWalkFields.mut", "_TupleWalkFields.imm",
    "_TupleWalkFields.opaque"})
  {
    SCOPED_TRACE(walk);
    llvm::Function* fn = walk_definition(compile, walk);
    ASSERT_NE(fn, nullptr);
    auto* sw = llvm::dyn_cast<llvm::SwitchInst>(
      fn->getEntryBlock().getTerminator());
    ASSERT_NE(sw, nullptr);

    // The lowest type id that goes to each distinct case. A capability
    // variant of a type with a case shares that case and can have any type id,
    // so only the lowest id of each case shows which types got the cases.
    std::map<llvm::BasicBlock*, uint64_t> lowest;

    for(auto& k : sw->cases())
    {
      uint64_t id = k.getCaseValue()->getZExtValue();
      auto found = lowest.find(k.getCaseSuccessor());

      if(found == lowest.end())
        lowest[k.getCaseSuccessor()] = id;
      else
        found->second = std::min(found->second, id);
    }

    EXPECT_EQ(lowest.size(), (size_t)GENTRACE_TUPLE_WALK_CASES);

    uint64_t highest_lowest = 0;

    for(auto& entry : lowest)
      highest_lowest = std::max(highest_lowest, entry.second);

    // Each case's lowest type id is below the type id of each Ck tuple type
    // that goes to the default.
    size_t to_default = 0;

    for(uint64_t type_id : ids)
    {
      if(switch_target(sw, type_id) == sw->getDefaultDest())
      {
        to_default++;
        EXPECT_LT(highest_lowest, type_id);
      }
    }

    EXPECT_GE(to_default, count - GENTRACE_TUPLE_WALK_CASES);

    // The premise: the variant shares the last Ck tuple type's case and has a
    // type id above that of some Ck tuple type that goes to the default.
    EXPECT_NE(switch_target(sw, ids.back()), sw->getDefaultDest());
    EXPECT_EQ(switch_target(sw, variant->type_id),
      switch_target(sw, ids.back()));
    EXPECT_TRUE(std::any_of(ids.begin(), ids.end(), [&](uint64_t type_id)
    {
      return (switch_target(sw, type_id) == sw->getDefaultDest()) &&
        (type_id < variant->type_id);
    }));
  }
}

// Holder types that differ only in the order of an intersection's parts share
// one trace function, as do tuple holders whose elements differ only in the
// order of a union's members. Type arguments keep their order: reach gives
// G[(A | B)] and G[(B | A)] separate descriptors, so holders that name them,
// directly or through a type alias, keep separate trace functions. G is held
// as iso beside Any val, so the union doesn't fold G into Any val.
TEST_F(CodegenTest, TraceHolderKeysIgnoreMemberOrderOutsideTypeArguments)
{
  const char* src =
    "trait T1\n"
    "  fun t1(): U8 => 0\n"
    "trait X\n"
    "  fun x(): U8 => 0\n"
    "trait U\n"
    "  fun u(): U8 => 0\n"
    "class K is (T1 & U)\n"
    "class A\n"
    "class B\n"
    "class C\n"
    "class G[P]\n"
    "type GA[P] is G[P]\n"
    "class Isect1\n"
    "  var x: ((T1 box & U box) | (X val & U val))\n"
    "  new create(x': ((T1 box & U box) | (X val & U val))) => x = x'\n"
    "class Isect2\n"
    "  var x: ((U val & X val) | (U box & T1 box))\n"
    "  new create(x': ((U val & X val) | (U box & T1 box))) => x = x'\n"
    "class Tuple1\n"
    "  var x: (((A val | B val), C val) | None)\n"
    "  new create(x': (((A val | B val), C val) | None)) => x = x'\n"
    "class Tuple2\n"
    "  var x: (((B val | A val), C val) | None)\n"
    "  new create(x': (((B val | A val), C val) | None)) => x = x'\n"
    "class Arg1\n"
    "  var x: (G[(A val | B val)] iso | Any val)\n"
    "  new create(x': (G[(A val | B val)] iso | Any val)) => x = consume x'\n"
    "class Arg2\n"
    "  var x: (G[(B val | A val)] iso | Any val)\n"
    "  new create(x': (G[(B val | A val)] iso | Any val)) => x = consume x'\n"
    "class Alias1\n"
    "  var x: (GA[(A val | B val)] iso | Any val)\n"
    "  new create(x': (GA[(A val | B val)] iso | Any val)) => x = consume x'\n"
    "class Alias2\n"
    "  var x: (GA[(B val | A val)] iso | Any val)\n"
    "  new create(x': (GA[(B val | A val)] iso | Any val)) => x = consume x'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Isect1(recover val K end); Isect2(recover val K end)\n"
    "    Tuple1((recover val A end, recover val C end))\n"
    "    Tuple2((recover val B end, recover val C end))\n"
    "    Arg1(recover iso G[(A val | B val)] end)\n"
    "    Arg2(recover iso G[(B val | A val)] end)\n"
    "    Alias1(recover iso G[(A val | B val)] end)\n"
    "    Alias2(recover iso G[(B val | A val)] end)";

  TEST_COMPILE(src);
  ASSERT_FALSE(compile->reach->any_typeargs_differ);

  auto* module = llvm::unwrap(compile->module);

  auto same = [&](const char* first, const char* second, bool expected)
  {
    SCOPED_TRACE(std::string(first) + " and " + second);
    auto* a = only_holder_trace(*module, first);
    auto* b = only_holder_trace(*module, second);
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    EXPECT_EQ(a == b, expected);
  };

  same("Isect1$Trace", "Isect2$Trace", true);
  same("Tuple1$Trace", "Tuple2$Trace", true);
  same("Arg1$Trace", "Arg2$Trace", false);
  same("Alias1$Trace", "Alias2$Trace", false);
}

// One forwarding method can stand for methods of several traits, which can
// declare the same parameter as an iso, as a ref or as another class. So its
// arguments have no noalias or dereferenceable attribute, whichever trait's
// method it was made from. Its receiver always has the same type, so it keeps
// its attribute. The parameters of other methods keep theirs.
TEST_F(CodegenTest, ForwardingMethodHasAttributesOnlyForItsReceiver)
{
  const char* src =
    "class Big\n"
    "  var a: U64 = 1\n"
    "  var b: U64 = 2\n"
    "class Small\n"
    "trait T1\n"
    "  fun ref f(a: Big iso, b: Small, n: U8): U64\n"
    "trait T2\n"
    "  fun ref f(a: Small, b: Big iso, n: U8): U64\n"
    "class C is (T1 & T2)\n"
    "  fun ref f(a: (Big | Small), b: (Big | Small), n: Any val): U64 => 0\n"
    "  fun ref own(a: Big iso): U64 => 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c: C ref = C\n"
    "    let t1: T1 ref = c\n"
    "    let t2: T2 ref = c\n"
    "    t1.f(recover Big end, Small, 1)\n"
    "    t2.f(Small, recover Big end, 1)\n"
    "    c.own(recover Big end)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* fn = module->getFunction("C$ref_f_ooCW");
  ASSERT_NE(fn, nullptr);
  ASSERT_FALSE(fn->isDeclaration());
  EXPECT_GT(fn->getArg(0)->getDereferenceableBytes(), (uint64_t)0);

  for(unsigned i = 1; i < fn->arg_size(); i++)
  {
    EXPECT_FALSE(fn->getArg(i)->hasNoAliasAttr()) << i;
    EXPECT_EQ(fn->getArg(i)->getDereferenceableBytes(), (uint64_t)0) << i;
  }

  auto* own = module->getFunction("C$ref_own_oW");
  ASSERT_NE(own, nullptr);
  EXPECT_TRUE(own->getArg(1)->hasNoAliasAttr());
  EXPECT_GT(own->getArg(1)->getDereferenceableBytes(), (uint64_t)0);
}

// Whether fn traces a message it sends: it calls pony_gc_send.
static bool traces_send(llvm::Function* fn)
{
  for(auto& bb : *fn)
  {
    for(auto& inst : bb)
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);

      if((call != nullptr) && (call->getCalledFunction() != nullptr) &&
        (call->getCalledFunction()->getName() == "pony_gc_send"))
        return true;
    }
  }

  return false;
}

// A send through a trait whose behaviour takes a Foo iso, to an actor whose
// behaviour takes a Foo val, is traced at the send site: the actor's forwarding
// method has a dispatch case that traces a Foo iso.
TEST_F(CodegenTest, SendToForwardingDispatchCaseIsInlined)
{
  const char* src =
    "class Foo\n"
    "trait tag I\n"
    "  be take(x: Foo iso)\n"
    "actor A is I\n"
    "  be take(x: Foo val) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let i: I = A\n"
    "    i.take(recover iso Foo end)";

  TEST_COMPILE(src);

  auto* create = find_defined_function_with_prefix(
    *llvm::unwrap(compile->module), "Main$tag_create");
  ASSERT_NE(create, nullptr);
  EXPECT_TRUE(traces_send(create));
}

// Two traits' behaviours take different classes and have one mangled name, so
// the actor has one forwarding method, whose dispatch case traces one of the
// classes. So only one of the two sends is traced at the send site.
TEST_F(CodegenTest, SendToAnotherTraitsForwardingDispatchCaseCallsSender)
{
  const char* src =
    "class Foo\n"
    "class Bar\n"
    "trait tag I1\n"
    "  be take(x: Foo iso)\n"
    "trait tag I2\n"
    "  be take(x: Bar iso)\n"
    "actor A is (I1 & I2)\n"
    "  be take(x: (Foo iso | Bar iso)) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a = A\n"
    "    send_foo(a)\n"
    "    send_bar(a)\n"
    "  fun send_foo(i: I1) => i.take(recover iso Foo end)\n"
    "  fun send_bar(i: I2) => i.take(recover iso Bar end)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* foo = find_defined_function_with_prefix(*module, "Main$ref_send_foo");
  auto* bar = find_defined_function_with_prefix(*module, "Main$ref_send_bar");
  ASSERT_NE(foo, nullptr);
  ASSERT_NE(bar, nullptr);
  EXPECT_NE(traces_send(foo), traces_send(bar));
}

// The order of a union's members can change what trace_type returns:
// (U64 | None | Foo iso | P) folds U64 and None into an unknown val and then
// meets Foo iso, so it traces dynamically, while (P | None | Foo iso | U64)
// folds P and None into a primitive and traces as an unknown mutable. A send
// through a trait whose behaviour takes the first, to an actor whose behaviour
// takes the second, isn't traced at the send site: it goes to the actor's
// sender, which traces as the actor's dispatch does. The same holds when the
// unions are tuple elements, where the machine word in the union already
// keeps the send from being traced at the site.
TEST_F(CodegenTest, ReorderedUnionWithAnotherTraceTypeCallsSender)
{
  for(bool element : {false, true})
  {
    SCOPED_TRACE(element ? "tuple element" : "parameter");
    std::string first = "(U64 | None | Foo iso | P)";
    std::string second = "(P | None | Foo iso | U64)";
    std::string arg = "recover iso Foo end";

    if(element)
    {
      first = "(" + first + ", U8)";
      second = "(" + second + ", U8)";
      arg = "(" + arg + ", U8(1))";
    }

    std::string src =
      "class Foo\n"
      "primitive P\n"
      "trait tag I\n"
      "  be take(x: " + first + ")\n"
      "actor A is I\n"
      "  be take(x: " + second + ") => None\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let i: I = A\n"
      "    i.take(" + arg + ")";

    TEST_COMPILE(src.c_str());

    auto* module = llvm::unwrap(compile->module);
    auto* create = find_defined_function_with_prefix(*module,
      "Main$tag_create");
    ASSERT_NE(create, nullptr);
    EXPECT_FALSE(traces_send(create));
  }
}

// A call through a trait can go straight to the class's method when the two
// take different tuple types with the same representation. Their mangled names
// differ, but a direct call boxes nothing. In a \noalloc\ caller, a call
// through the vtable would be a link error.
TEST_F(CodegenTest, TraitCallWithAnotherTupleTypeIsDirect)
{
  const char* src =
    "class val Foo\n"
    "trait val T\n"
    "  fun f(p: (Foo, Foo)): USize\n"
    "class val C is T\n"
    "  fun f(p: (Any val, Foo)): USize => 1\n"
    "class val D is T\n"
    "  fun f(p: (Foo, Any val)): USize => 2\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    run(C)\n"
    "    run(D)\n"
    "  fun run(t: T): USize => t.f((Foo, Foo))";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);
  auto* run = find_defined_function_with_prefix(*module, "Main$box_run");
  ASSERT_NE(run, nullptr);

  size_t direct = 0;

  for(auto& block : *run)
  {
    for(auto& inst : block)
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);

      if(call == nullptr)
        continue;

      // getCalledFunction gives NULL here, because the two tuples have
      // different LLVM types.
      llvm::StringRef name = call->getCalledOperand()->getName();

      if(name.starts_with("C$val_f_") || name.starts_with("D$val_f_"))
        direct++;
    }
  }

  EXPECT_EQ(direct, (size_t)2);
}

// A send through a trait whose behaviour takes (Foo iso | Bar val | Baz iso),
// to an actor whose behaviour takes (Baz iso | Bar val | Foo iso), traces at
// the send site: the two parameter types trace the same way, so the sender and
// the actor's dispatch call one holder trace function. A program that takes
// the fallback keeps member order in its holder keys, so there the send
// goes to the actor's sender and isn't traced at the send site.
TEST_F(CodegenTest, TraceHolderTraitSendWithReorderedUnionIsInlined)
{
  for(bool fallback : {false, true})
  {
    SCOPED_TRACE(fallback ? "fallback" : "no fallback");
    std::string src = std::string(uncompared_types) +
      "class Foo\n"
      "class Bar\n"
      "class Baz\n"
      "class G[X: #any*]\n"
      "trait tag I\n"
      "  be take(x: (Foo iso | Bar val | Baz iso))\n"
      "actor A is I\n"
      "  be take(x: (Baz iso | Bar val | Foo iso)) => None\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let i: I = A\n"
      "    i.take(recover iso Foo end)";

    if(fallback)
      src +=
        "\n"
        "    let g2 = G[Two]\n"
        "    let g1 = G[Mid]\n"
        "    let g3 = G[Three]";

    TEST_COMPILE(src.c_str());
    ASSERT_EQ(compile->reach->any_typeargs_differ, fallback);

    auto* module = llvm::unwrap(compile->module);
    auto* create = find_defined_function_with_prefix(*module,
      "Main$tag_create");
    ASSERT_NE(create, nullptr);

    if(fallback)
    {
      EXPECT_FALSE(traces_send(create));
      continue;
    }

    auto* dispatch = find_defined_function_with_prefix(*module, "A$Dispatch");
    ASSERT_NE(dispatch, nullptr);
    auto sent = holder_calls(compile, create);
    ASSERT_EQ(sent.size(), 1u);
    EXPECT_EQ(holder_calls(compile, dispatch), sent);
  }
}

// In `reg[U8]`, `addressof b.id[A]` is a function without a result that calls
// the sender of `id[U8]`, and in `reg[U16]` one that calls the sender of
// `id[U16]`.
TEST_F(CodegenTest, AddressofGenericBehaviourPointsAtItsInstantiation)
{
  const char* src =
    "use @sink[None](...)\n"
    "actor Act\n"
    "  be id[A: Any val](a: A) => None\n"
    "primitive Caller\n"
    "  fun reg[A: Any val](b: Act) =>\n"
    "    @sink(addressof b.id[A])\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Caller.reg[U8](Act)\n"
    "    Caller.reg[U16](Act)";

  TEST_COMPILE(src);

  auto* module = llvm::unwrap(compile->module);

  for(std::string arg : {"U8", "U16"})
  {
    SCOPED_TRACE(arg);
    auto* reg = find_defined_function_with_prefix(*module,
      ("Caller$val_reg__" + arg + "_val").c_str());
    ASSERT_NE(reg, nullptr);

    std::vector<std::string> pointers;

    for(auto& bb : *reg)
    {
      for(auto& inst : bb)
      {
        auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);

        if((call == nullptr) || (call->getCalledFunction() == nullptr) ||
          (call->getCalledFunction()->getName() != "sink"))
          continue;

        pointers.push_back(call->getArgOperand(0)->getName().str());
      }
    }

    ASSERT_EQ(pointers.size(), 1u);
    EXPECT_TRUE(llvm::StringRef(pointers[0]).starts_with(
      "Act$tag_id__" + arg + "_val")) << pointers[0];
    EXPECT_TRUE(llvm::StringRef(pointers[0]).ends_with(
      "__send_.c_void_callback")) << pointers[0];
  }
}

// Two errors about one pair of structs can have the same texts and differ in
// the places or the number of their frames. The same one stays, whichever comes
// first.
TEST_F(CodegenTest, HeldReportsWithOneTextKeepTheFirstPlace)
{
  const char* src =
    "struct A\n"
    "struct B\n"
    "interface Test\n"
    "  fun z(a: A,\n"
    "    b: B)";

  DO(test_compile(src, "expr"));
  ast_t* first = type_of("a");
  ast_t* second = type_of("b");
  ASSERT_LT(ast_line(first), ast_line(second));

  // Each report has the headline, and frames with one text at these places.
  std::vector<std::vector<ast_t*>> in_order = {{first}, {first, first},
    {first, second}, {second}};

  for(size_t i = 0; i < in_order.size(); i++)
  {
    for(size_t j = 0; j < in_order.size(); j++)
    {
      if(i == j)
        continue;

      compile_t c;
      memset(&c, 0, sizeof(c));
      c.opt = &opt;

      for(size_t k : {i, j})
      {
        errorframe_t frame = NULL;
        ast_error_frame(&frame, first, "headline");

        for(ast_t* at : in_order[k])
          ast_error_frame(&frame, at, "one text");

        codegen_hold_report(&c, REPORT_STRUCT, first, second, NULL, &frame);
      }

      ASSERT_EQ((size_t)1, c.held_report_count);
      const errormsg_t* info = c.held_reports[0].frame->frame;

      for(ast_t* at : in_order[std::min(i, j)])
      {
        ASSERT_TRUE(info != NULL) << i << " " << j;
        EXPECT_EQ(ast_line(at), info->line) << i << " " << j;
        info = info->frame;
      }

      EXPECT_TRUE(info == NULL) << i << " " << j;
      codegen_report_held(&c);
    }
  }
}

TEST_F(CodegenTest, AsCastUnconstrainedTypeParamMixedUnionDenied)
{
  struct
  {
    const char* param;
    const char* body;
    const char* type_arg;
    const char* arg;
    const char* match_type;
    const char* pattern_type;
    const char* denied;
  } const casts[] = {
    {"(T | A iso)",
      "      (x as A iso).n = 5\n",
      "A val", "a",
      "(T #any | A iso)", "A iso",
      "matching #any with A iso could violate capabilities: #any isn't a "
      "subcap of iso"},
    {"(T | A iso)",
      "      let a: A iso = (consume x) as A iso^\n"
      "      a.n = 5\n",
      "A val", "a",
      "(T #any ^ | A iso^)", "A iso^",
      "matching #any^ with A iso^ could violate capabilities: #any^ isn't a "
      "subcap of iso^"},
    {"(T | (A iso, U32))",
      "      (let a: A iso, let _: U32) = (consume x) as (A iso^, U32)\n"
      "      a.n = 5\n",
      "(A val, U32)", "(a, 1)",
      "(T #any ^ | (A iso^, U32 val^))", "(A iso^, U32 val)",
      "matching #any^ with A iso^ could violate capabilities: #any^ isn't a "
      "subcap of iso^"}
  };

  for(auto& c : casts)
  {
    std::string src = std::string(
      "class A\n"
      "  var n: U64 = 0\n"
      "primitive P\n"
      "  fun f[T](x: ") + c.param + "): Bool =>\n"
      "    try\n" + c.body +
      "      true\n"
      "    else\n"
      "      false\n"
      "    end\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let a: A val = A\n"
      "    P.f[" + c.type_arg + "](" + c.arg + ")\n";
    SCOPED_TRACE(src);
    TearDown();
    SetUp();

    const char* errs[] = {
      "this capture violates capabilities, because the match would need to "
      "differentiate by capability at runtime instead of matching on type "
      "alone", NULL};
    DO(test_expected_errors(src.c_str(), "expr", errs));
    DO(check_error_line(0, 6));
    DO(check_frame_contains(0,
      (std::string("match type: ") + c.match_type).c_str()));
    DO(check_frame_exact(0,
      (std::string("pattern type: ") + c.pattern_type).c_str()));
    DO(check_frame_exact(0, c.denied));
  }
}

TEST_F(CodegenTest, TraceGenericHolderWithOwnTraceModes)
{
  const char* src =
    "class X\n"
    "class Box[A: Any #any*]\n"
    "  let s: String = \"read\"\n"
    "class Hold[A: Any #any*]\n"
    "  let plain: (Box[A] val | Box[A!] tag)\n"
    "  let tuple: ((U8, Box[A] val) | (U8, Box[A!] tag))\n"
    "  let kept: (Box[A] val | Box[A!] val)\n"
    "  new create(b: Box[A] val) =>\n"
    "    plain = b\n"
    "    tuple = (U8(1), b)\n"
    "    kept = b\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Hold[X iso^](recover val Box[X iso^] end)\n"
    "    Hold[X iso](recover val Box[X iso] end)\n";

  TEST_COMPILE(src);
  ASSERT_TRUE(pony_specific_opt(compile));
}

TEST_F(CodegenTest, TraceIntersectionMemberOrderInFallback)
{
  std::string src = std::string(uncompared_types) +
    "primitive P1\n"
    "class W[X]\n"
    "interface LoopI\n"
    "  fun f(): LoopI\n"
    "trait T\n"
    "trait U\n"
    "trait V\n"
    "class C is (T & LoopI)\n"
    "  fun f(): LoopI => C\n"
    "class D is V\n"
    "class GrowBare[A] is (T & U)\n"
    "  fun f(): GrowBare[W[A]] => GrowBare[W[A]]\n"
    "class G[A]\n"
    "  new create() => None\n"
    "type A1 is ((T ref & LoopI ref) | V tag | U ref)\n"
    "type A2 is ((LoopI ref & T ref) | V tag | U ref)\n"
    "class Holder\n"
    "  let a: A1\n"
    "  let b: A2\n"
    "  new create(a': A1, b': A2) =>\n"
    "    a = a'\n"
    "    b = b'\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    take(recover iso Holder(C, C) end)\n"
    "    take(recover iso Holder(D, D) end)\n"
    "    take(recover iso Holder(GrowBare[P1], GrowBare[P1]) end)\n"
    "    G[Two]\n"
    "    G[Mid]\n"
    "    G[Three]\n"
    "  be take(x: Holder iso) => None\n";

  TEST_COMPILE(src.c_str());
  ASSERT_TRUE(compile->reach->any_typeargs_differ);
  ASSERT_TRUE(pony_specific_opt(compile));
}

TEST_F(CodegenTest, TraceUndecidedBareLambdaTupleUnions)
{
  const char* const cases[] = {
    // Beside numbers and a struct-bearing tuple.
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "type Two is @{(GrowTwo[U8]): None}\n"
    "type Three is @{(GrowThree[U8]): None}\n"
    "struct S\n"
    "class C\n"
    "actor Main\n"
    "  var _numbers: ((Two, ((U8, U8) | None)) | None) = None\n"
    "  var _struct: ((U8, (Two, (S, C))) | None) = None\n"
    "  let _any: Array[((Two, Any ref) | (Three, Any tag) | None)] = "
    "_any.create()\n"
    "  new create(env: Env) =>\n"
    "    C\n"
    "    let numbers: ((U8, U8) | None) = (1, 2)\n",

    // Beside recursive Any tuples (termination check).
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "type Two is @{(GrowTwo[U8]): None}\n"
    "type Three is @{(GrowThree[U8]): None}\n"
    "actor Main\n"
    "  var _held:\n"
    "    ( (Two, Any ref) | (Three, Any ref) | (Two, (Any val, U8))\n"
    "    | (Two, (Any val, U16)) | (Two, (Any val, U32))\n"
    "    | (Two, (Any val, U64)) | (Two, (Any val, I8))\n"
    "    | (Two, (Any val, I16)) | (Two, (U8, Any val))\n"
    "    | (Two, (U16, Any val)) | None ) = None\n"
    "  new create(env: Env) =>\n"
    "    let numbers: Any val = (U8(1), U8(1))\n"
    "    let a: Any val = (numbers, U8(1))\n"
    "    let b: Any val = (numbers, U16(1))\n"
    "    let c: Any val = (numbers, U32(1))\n"
    "    let d': Any val = (numbers, U64(1))\n"
    "    let e: Any val = (numbers, I8(1))\n"
    "    let f: Any val = (numbers, I16(1))\n",

    // Beside a struct tuple (Any cannot hold a struct tuple).
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "type Two is @{(GrowTwo[U8]): None}\n"
    "type Three is @{(GrowThree[U8]): None}\n"
    "struct S\n"
    "class C\n"
    "actor Main\n"
    "  var _held:\n"
    "    ((Two, (Any tag | (S, C ref))) | (Three, ((S, C ref) | None))"
    " | None) = None\n"
    "  new create(env: Env) => C\n",

    // Nested unions with 10 Pair arms and 8 Level wrappers (non-exponential).
    "class W[A]\n"
    "interface GrowTwo[A]\n"
    "  fun f(): GrowTwo[W[A]]\n"
    "interface GrowThree[A]\n"
    "  fun f(): GrowThree[W[A]]\n"
    "type Pair[A] is\n"
    "  ((@{(GrowTwo[A]): None}, A) | (@{(GrowThree[A]): None}, A) | None)\n"
    "class C\n"
    "type Two is @{(GrowTwo[U8]): None}\n"
    "type Three is @{(GrowThree[U8]): None}\n"
    "type Level0 is ((Two, C ref) | (Three, C ref) | None)\n"
    "type Level1 is ((Two, Level0) | (Three, Level0) | None)\n"
    "type Level2 is ((Two, Level1) | (Three, Level1) | None)\n"
    "type Level3 is ((Two, Level2) | (Three, Level2) | None)\n"
    "type Level4 is ((Two, Level3) | (Three, Level3) | None)\n"
    "type Level5 is ((Two, Level4) | (Three, Level4) | None)\n"
    "type Level6 is ((Two, Level5) | (Three, Level5) | None)\n"
    "type Level7 is ((Two, Level6) | (Three, Level6) | None)\n"
    "actor Main\n"
    "  let _held:\n"
    "    ( (String, Pair[U8], Pair[I8], Pair[U16], Pair[I16], Pair[U32],\n"
    "       Pair[I32], Pair[U64], Pair[I64], Pair[U128], Pair[I128], C ref)\n"
    "    | (String, Pair[U8], Pair[I8], Pair[U16], Pair[I16], Pair[U32],\n"
    "       Pair[I32], Pair[U64], Pair[I64], Pair[U128], Pair[I128], C val)\n"
    "    | None ) = None\n"
    "  let _levels: Level7 = None\n"
    "  new create(env: Env) => C\n",
  };

  for(const char* src : cases)
  {
    SCOPED_TRACE(src);
    TearDown();
    SetUp();
    TEST_COMPILE(src);
    ASSERT_TRUE(pony_specific_opt(compile));
  }
}

TEST_F(CodegenTest, DefaultArgumentWithTraceModePerTypeArgument)
{
  const char* src =
    "class X\n"
    "class Box[A: Any #any*]\n"
    "  let s: String = \"read\"\n"
    "primitive Mk[A: Any #any*]\n"
    "  fun apply(): (Box[A] val | Box[A!] tag) => recover val Box[A] end\n"
    "actor Sink\n"
    "  be take[A: Any #send](x: A) => None\n"
    "trait T\n"
    "  fun f(x: None = None)\n"
    "class C[A: Any #any*] is T\n"
    "  new create() => None\n"
    "  fun f(x: None = Sink.create().take[(Box[A] val | Box[A!] tag)](\n"
    "    Mk[A]())) => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let ts = [as T: C[X iso]; C[X iso^]]\n"
    "    for t in ts.values() do t.f() end\n";

  TEST_COMPILE(src);
  ASSERT_TRUE(pony_specific_opt(compile));
}

TEST_F(CodegenTest, TypeAliasTupleTraceUnion)
{
  const char* src =
    "type _Pair is (U64, U64)\n"
    "type _Wrap is (_Pair | String)\n"
    "actor Main\n"
    "  var _direct: ((String, _Pair) | None) = None\n"
    "  var _wrapped: ((String, _Wrap) | None) = None\n"
    "  new create(env: Env) =>\n"
    "    _direct = (\"hello\", (U64(1), U64(2)))\n"
    "    _wrapped = (\"world\", (U64(3), U64(4)))\n";

  TEST_COMPILE(src);
  ASSERT_TRUE(pony_specific_opt(compile));
}

TEST_F(CodegenTest, TupleWithUnionElement)
{
  // Regression for #849.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => meaning_of_life()\n"
    "  fun meaning_of_life(): (String, (String | U32)) =>\n"
    "    let x = U32(1)\n"
    "    (\"hi\", \"hi\")\n";

  TEST_COMPILE(src);
  ASSERT_TRUE(pony_specific_opt(compile));
}

TEST_F(CodegenTest, ExhaustiveMatchOnGenericUnionTypeParam)
{
  // Regression for #3447.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) => Dealer.from[U8](0)\n"
    "class Dealer\n"
    "  new from[U: (U8 | Dealer val)](u: U val) =>\n"
    "    match \\exhaustive\\ u\n"
    "    | let u': U8 => None\n"
    "    | let u': Dealer val => None\n"
    "    end\n";

  TEST_COMPILE(src);
  ASSERT_TRUE(pony_specific_opt(compile));
}

TEST_F(CodegenTest, BareLambdaStoredInClassField)
{
  // Regression for #4479.
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let cb: Callbacks = Callbacks\n"
    "class Callbacks\n"
    "  var cbi: @{(): None}\n"
    "  new create() =>\n"
    "    cbi = @{() => None}\n";

  TEST_COMPILE(src);
  ASSERT_TRUE(pony_specific_opt(compile));
}

// Each alias contains an array of every alias. Comparing two aliases without
// memoizing visited pairs does not finish in reasonable time.
TEST_F(CodegenTest, RecursiveAliasesAllLinked)
{
  const char* src =
    "class C0\n"
    "class C1\n"
    "class C2\n"
    "class C3\n"
    "type E0 is (Array[E0] | Array[E1] | Array[E2] | Array[E3] | C0)\n"
    "type E1 is (Array[E0] | Array[E1] | Array[E2] | Array[E3] | C1)\n"
    "type E2 is (Array[E0] | Array[E1] | Array[E2] | Array[E3] | C2)\n"
    "type E3 is (Array[E0] | Array[E1] | Array[E2] | Array[E3] | C3)\n"
    "class H\n"
    "  var h: ((Array[E0] ref, U8) | (Array[E1] val, U8) | None) = None\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    take(recover iso H end)\n"
    "  be take(h: H iso) => None\n";

  TEST_COMPILE(src);
  auto* module = llvm::unwrap(compile->module);
  ASSERT_NE(find_defined_function_with_prefix(*module, "H$Trace"), nullptr);
  ASSERT_TRUE(pony_specific_opt(compile));
}

// Each alias contains an array of itself and an array of the next alias in the
// cycle. The recursion guard in type_identity stops with SAME_UNKNOWN when
// comparing two uses of one alias, but the two uses are the same type, so
// tracing does not depend on that unknown result.
TEST_F(CodegenTest, RecursiveAliasesSyntaxTree)
{
  const char* src =
    "class N0\n"
    "class N1\n"
    "class N2\n"
    "class N3\n"
    "class N4\n"
    "class N5\n"
    "class N6\n"
    "class N7\n"
    "class N8\n"
    "class N9\n"
    "class N10\n"
    "class N11\n"
    "type E0 is (N0 | N1 | Array[E0] | Array[E1])\n"
    "type E1 is (N2 | N3 | Array[E1] | Array[E2])\n"
    "type E2 is (N4 | N5 | Array[E2] | Array[E3])\n"
    "type E3 is (N6 | N7 | Array[E3] | Array[E4])\n"
    "type E4 is (N8 | N9 | Array[E4] | Array[E5])\n"
    "type E5 is (N10 | N11 | Array[E5] | Array[E0])\n"
    "class H\n"
    "  var h: ((Array[E0] ref, U8) | (Array[(E0 | None)] val, U8) | None) =\n"
    "    None\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    take(recover iso H end)\n"
    "  be take(h: H iso) => None\n";

  TEST_COMPILE(src);
  auto* module = llvm::unwrap(compile->module);
  ASSERT_NE(find_defined_function_with_prefix(*module, "H$Trace"), nullptr);
  ASSERT_TRUE(pony_specific_opt(compile));
}

TEST_F(CodegenTest, GcHelpersShareIdenticalRootsAndSeparateDistinctOnes)
{
  auto count_helpers = [](llvm::Module& m, llvm::StringRef prefix)
  {
    std::vector<llvm::Function*> found;
    for(auto& fn : m)
    {
      if(!fn.isDeclaration() && fn.getName().starts_with(prefix))
        found.push_back(&fn);
    }
    return found;
  };
  auto find_helpers_in = [](llvm::Function& fn, llvm::StringRef prefix,
    bool is_call, std::set<llvm::Function*>& uniq) -> size_t
  {
    size_t count = 0;
    for(auto& bb : fn)
    {
      for(auto& inst : bb)
      {
        if(!is_call)
        {
          if(auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst))
            if(auto* v =
              llvm::dyn_cast<llvm::Function>(store->getValueOperand()))
              if(v->getName().starts_with(prefix))
              {
                uniq.insert(v);
                count++;
              }
        }
        else if(auto* call = llvm::dyn_cast<llvm::CallBase>(&inst))
        {
          if(auto* v = call->getCalledFunction())
            if(v->getName().starts_with(prefix))
            {
              uniq.insert(v);
              count++;
            }
        }
      }
    }
    return count;
  };
  auto find_helper_in = [&](llvm::Module& m, const char* fn_prefix,
    llvm::StringRef helper_prefix, bool is_call) -> llvm::Function*
  {
    auto* fn = find_defined_function_with_prefix(m, fn_prefix);
    if(fn == nullptr)
      return nullptr;
    std::set<llvm::Function*> uniq;
    find_helpers_in(*fn, helper_prefix, is_call, uniq);
    return (uniq.size() == 1u) ? *uniq.begin() : nullptr;
  };

  {
    SCOPED_TRACE("identical_roots_share_helpers");
    const char* src =
      "class Foo\n"
      "  var x: U64 = 0\n"
      "  var last: (Foo | None) = None\n"
      "  fun ref work(n: U64): U64 =>\n"
      "    var i: U64 = 0\n"
      "    while i < n do\n"
      "      let t: Foo = Foo\n"
      "      last = t\n"
      "      i = i + 1\n"
      "    end\n"
      "    x\n"
      "class Bar\n"
      "  let y: U64 = 1\n"
      "actor Main\n"
      "  var out: U64 = 0\n"
      "  new create(env: Env) => run()\n"
      "  be run() =>\n"
      "    let a: Foo = Foo\n"
      "    let b: Foo = Foo\n"
      "    let s: Bar val = recover val Bar end\n"
      "    a.work(1)\n"
      "    a.work(2)\n"
      "    a.work(3)\n"
      "    var j: U64 = 0\n"
      "    while j < 2 do\n"
      "      out = out + a.x + b.x + s.y\n"
      "      j = j + 1\n"
      "    end\n"
      "    while j < 4 do\n"
      "      out = out + a.x + b.x + s.y\n"
      "      j = j + 1\n"
      "    end\n"
      "    while j < 6 do\n"
      "      out = out + a.x + b.x + s.y\n"
      "      j = j + 1\n"
      "    end\n";

    opt.release = false;
    TEST_COMPILE(src);
    auto* m = llvm::unwrap(compile->module);

    auto traces = count_helpers(*m, "gc_trace_frame");
    auto finishes = count_helpers(*m, "gc_finish_roots");
    for(auto* fn : traces)
    {
      EXPECT_TRUE(fn->hasPrivateLinkage());
      EXPECT_EQ(llvm::GlobalValue::UnnamedAddr::Global, fn->getUnnamedAddr());
    }
    for(auto* fn : finishes)
    {
      EXPECT_TRUE(fn->hasPrivateLinkage());
      EXPECT_EQ(llvm::GlobalValue::UnnamedAddr::Global, fn->getUnnamedAddr());
    }

    auto* run = find_defined_function_with_prefix(*m, "Main$tag_run_");
    ASSERT_NE(run, nullptr);
    std::set<llvm::Function*> run_traces;
    std::set<llvm::Function*> run_finishes;
    EXPECT_EQ(3u, find_helpers_in(*run, "gc_trace_frame", false, run_traces));
    EXPECT_EQ(1u, run_traces.size());
    EXPECT_EQ(3u,
      find_helpers_in(*run, "gc_finish_roots", true, run_finishes));
    EXPECT_EQ(1u, run_finishes.size());
  }

  {
    SCOPED_TRACE("reordered_union_and_kind_separation");
    const char* src =
      "class Foo\n"
      "  var x: U64 = 0\n"
      "  fun ref work(n: U64): U64 =>\n"
      "    var i: U64 = 0\n"
      "    while i < n do Bar; i = i + 1 end\n"
      "    x\n"
      "class Bar\n"
      "  var y: U64 = 0\n"
      "actor Main\n"
      "  var out: U64 = 0\n"
      "  new create(env: Env) => a(true); b(false)\n"
      "  be a(pick: Bool) =>\n"
      "    let u: (Foo ref | Bar ref) = if pick then Foo else Bar end\n"
      "    let f: Foo = Foo\n"
      "    f.work(1)\n"
      "    var i: U64 = 0\n"
      "    while i < 2 do\n"
      "      match u\n"
      "      | let x: Foo => out = out + x.x + f.x\n"
      "      | let y: Bar => out = out + y.y + f.x\n"
      "      end\n"
      "      i = i + 1\n"
      "    end\n"
      "  be b(pick: Bool) =>\n"
      "    let u: (Bar ref | Foo ref) = if pick then Foo else Bar end\n"
      "    let f: Foo = Foo\n"
      "    f.work(1)\n"
      "    var i: U64 = 0\n"
      "    while i < 2 do\n"
      "      match u\n"
      "      | let x: Foo => out = out + x.x + f.x\n"
      "      | let y: Bar => out = out + y.y + f.x\n"
      "      end\n"
      "      i = i + 1\n"
      "    end\n";

    opt.release = false;
    TEST_COMPILE(src);
    auto* m = llvm::unwrap(compile->module);
    auto* trace_a = find_helper_in(*m, "Main$tag_a_", "gc_trace_frame", false);
    auto* trace_b = find_helper_in(*m, "Main$tag_b_", "gc_trace_frame", false);
    auto* finish_a = find_helper_in(*m, "Main$tag_a_", "gc_finish_roots", true);
    auto* finish_b = find_helper_in(*m, "Main$tag_b_", "gc_finish_roots", true);
    ASSERT_NE(nullptr, trace_a);
    ASSERT_NE(nullptr, finish_a);
    EXPECT_EQ(trace_a, trace_b);
    EXPECT_EQ(finish_a, finish_b);
    EXPECT_NE(trace_a, finish_a);
  }

  {
    SCOPED_TRACE("distinct_order_caps_tuples_stored_and_element_order");
    const char* src =
      "primitive Work\n"
      "  fun next(i: U64): U64 => i + 1\n"
      "  fun spin(n: U64): U64 =>\n"
      "    var i: U64 = 0\n"
      "    while i < n do i = next(i) end\n"
      "    i\n"
      "class Foo\n"
      "  var x: U64 = 0\n"
      "class Bar\n"
      "  var y: U64 = 0\n"
      "actor Main\n"
      "  var out: U64 = 0\n"
      "  new create(env: Env) =>\n"
      "    let f: Foo val = recover val Foo end\n"
      "    let t: Foo tag = f\n"
      "    order1(); order2()\n"
      "    cap_ref(); cap_val(f); cap_tag(t)\n"
      "    su1(true); su2(true)\n"
      "    tup_bool(); tup_u8()\n"
      "    tup_ord1(true); tup_ord2(true)\n"
      "    _tup_diff1((None, Bar)); _tup_diff2((None, Bar))\n"
      "    _tup_same1((Foo, Foo)); _tup_same2((Foo, Foo))\n"
      "  be order1() =>\n"
      "    let a: Foo ref = Foo\n"
      "    let b: Bar ref = Bar\n"
      "    Work.spin(1)\n"
      "    var i: U64 = 0\n"
      "    while i < 2 do out = out + a.x + b.y; i = i + 1 end\n"
      "  be order2() =>\n"
      "    let b: Bar ref = Bar\n"
      "    let a: Foo ref = Foo\n"
      "    Work.spin(1)\n"
      "    var i: U64 = 0\n"
      "    while i < 2 do out = out + a.x + b.y; i = i + 1 end\n"
      "  be cap_ref() =>\n"
      "    let a: Foo ref = Foo\n"
      "    Work.spin(1)\n"
      "    var i: U64 = 0\n"
      "    while i < 2 do out = out + a.x; i = i + 1 end\n"
      "  be cap_val(a: Foo val) =>\n"
      "    Work.spin(1)\n"
      "    var i: U64 = 0\n"
      "    while i < 2 do out = out + a.x; i = i + 1 end\n"
      "  be cap_tag(a: Foo tag) =>\n"
      "    Work.spin(1)\n"
      "    var i: U64 = 0\n"
      "    while i < 2 do\n"
      "      if a is a then out = out + 1 end\n"
      "      i = i + 1\n"
      "    end\n"
      "  be su1(pick: Bool) =>\n"
      "    let f0: Foo ref = Foo\n"
      "    let t0: Foo tag = f0\n"
      "    let x: ((None, Foo ref) | (U8, Foo tag)) =\n"
      "      if pick then (None, f0) else (U8(1), t0) end\n"
      "    Work.spin(1)\n"
      "    match x\n"
      "    | (None, let f: Foo ref) => out = out + f.x\n"
      "    else out = out + 1\n"
      "    end\n"
      "  be su2(pick: Bool) =>\n"
      "    let f0: Foo ref = Foo\n"
      "    let t0: Foo tag = f0\n"
      "    let x: ((None, Foo tag) | (U8, Foo ref)) =\n"
      "      if pick then (None, t0) else (U8(1), f0) end\n"
      "    Work.spin(1)\n"
      "    match x\n"
      "    | (let n: U8, let f: Foo ref) => out = out + f.x\n"
      "    else out = out + 1\n"
      "    end\n"
      "  be tup_bool() =>\n"
      "    let x: (Bool, Foo ref) = (true, Foo)\n"
      "    Work.spin(1)\n"
      "    Work.spin(2)\n"
      "    var i: U64 = 0\n"
      "    while i < 2 do out = out + x._2.x; i = i + 1 end\n"
      "    while i < 4 do out = out + x._2.x; i = i + 1 end\n"
      "  be tup_u8() =>\n"
      "    let x: (U8, Foo ref) = (U8(1), Foo)\n"
      "    Work.spin(1)\n"
      "    var i: U64 = 0\n"
      "    while i < 2 do out = out + x._2.x; i = i + 1 end\n"
      "  be tup_ord1(pick: Bool) =>\n"
      "    let x: ((None | U8 | Foo ref), Bar ref) =\n"
      "      (if pick then Foo else U8(1) end, Bar)\n"
      "    Work.spin(1)\n"
      "    var i: U64 = 0\n"
      "    while i < 2 do out = out + x._2.y; i = i + 1 end\n"
      "  be tup_ord2(pick: Bool) =>\n"
      "    let x: ((Foo ref | None | U8), Bar ref) =\n"
      "      (if pick then Foo else U8(1) end, Bar)\n"
      "    Work.spin(1)\n"
      "    var i: U64 = 0\n"
      "    while i < 2 do out = out + x._2.y; i = i + 1 end\n"
      "  fun ref _tup_diff1(x: ((None | U8 | Foo ref), Bar ref)) => None\n"
      "  fun ref _tup_diff2(x: ((Foo ref | None | U8), Bar ref)) => None\n"
      "  fun ref _tup_same1(x: ((Foo ref | Bar ref), Foo ref)) => None\n"
      "  fun ref _tup_same2(x: ((Bar ref | Foo ref), Foo ref)) => None\n";

    opt.release = false;
    TEST_COMPILE(src);
    auto* m = llvm::unwrap(compile->module);
    auto* t_order1 = find_helper_in(*m, "Main$tag_order1_", "gc_trace_frame",
      false);
    auto* t_order2 = find_helper_in(*m, "Main$tag_order2_", "gc_trace_frame",
      false);
    auto* f_order1 = find_helper_in(*m, "Main$tag_order1_", "gc_finish_roots",
      true);
    auto* f_order2 = find_helper_in(*m, "Main$tag_order2_", "gc_finish_roots",
      true);
    auto* t_ref = find_helper_in(*m, "Main$tag_cap_ref_", "gc_trace_frame",
      false);
    auto* t_val = find_helper_in(*m, "Main$tag_cap_val_", "gc_trace_frame",
      false);
    auto* t_tag = find_helper_in(*m, "Main$tag_cap_tag_", "gc_trace_frame",
      false);
    auto* f_ref = find_helper_in(*m, "Main$tag_cap_ref_", "gc_finish_roots",
      true);
    auto* f_val = find_helper_in(*m, "Main$tag_cap_val_", "gc_finish_roots",
      true);
    auto* f_tag = find_helper_in(*m, "Main$tag_cap_tag_", "gc_finish_roots",
      true);
    auto* t_su1 = find_helper_in(*m, "Main$tag_su1_", "gc_trace_frame", false);
    auto* t_su2 = find_helper_in(*m, "Main$tag_su2_", "gc_trace_frame", false);
    auto* t_tb = find_helper_in(*m, "Main$tag_tup_bool_", "gc_trace_frame",
      false);
    auto* t_tu = find_helper_in(*m, "Main$tag_tup_u8_", "gc_trace_frame",
      false);
    auto* f_tb = find_helper_in(*m, "Main$tag_tup_bool_", "gc_finish_roots",
      true);
    auto* f_tu = find_helper_in(*m, "Main$tag_tup_u8_", "gc_finish_roots",
      true);
    auto* t_to1 = find_helper_in(*m, "Main$tag_tup_ord1_", "gc_trace_frame",
      false);
    auto* t_to2 = find_helper_in(*m, "Main$tag_tup_ord2_", "gc_trace_frame",
      false);
    auto* f_to1 = find_helper_in(*m, "Main$tag_tup_ord1_", "gc_finish_roots",
      true);
    auto* f_to2 = find_helper_in(*m, "Main$tag_tup_ord2_", "gc_finish_roots",
      true);

    ASSERT_NE(nullptr, t_order1);
    ASSERT_NE(nullptr, t_order2);
    ASSERT_NE(nullptr, f_order1);
    ASSERT_NE(nullptr, f_order2);
    ASSERT_NE(nullptr, t_ref);
    ASSERT_NE(nullptr, t_val);
    ASSERT_NE(nullptr, t_tag);
    ASSERT_NE(nullptr, f_ref);
    ASSERT_NE(nullptr, f_val);
    ASSERT_NE(nullptr, f_tag);
    ASSERT_NE(nullptr, t_su1);
    ASSERT_NE(nullptr, t_su2);
    ASSERT_NE(nullptr, t_tb);
    ASSERT_NE(nullptr, t_tu);
    ASSERT_NE(nullptr, f_tb);
    ASSERT_NE(nullptr, f_tu);
    ASSERT_NE(nullptr, t_to1);
    ASSERT_NE(nullptr, t_to2);
    ASSERT_NE(nullptr, f_to1);
    ASSERT_NE(nullptr, f_to2);

    // All three capability helpers must have identical 1-root signatures.
    EXPECT_EQ(2u, f_ref->arg_size());
    EXPECT_EQ(2u, f_val->arg_size());
    EXPECT_EQ(2u, f_tag->arg_size());

    EXPECT_NE(t_order1, t_order2);
    EXPECT_NE(f_order1, f_order2);
    EXPECT_NE(t_order1, t_ref);
    EXPECT_NE(f_order1, f_ref);
    EXPECT_NE(t_ref, t_val);
    EXPECT_NE(t_ref, t_tag);
    EXPECT_NE(t_val, t_tag);
    EXPECT_NE(f_ref, f_val);
    EXPECT_NE(f_ref, f_tag);
    EXPECT_NE(f_val, f_tag);
    EXPECT_NE(t_su1, t_su2);
    EXPECT_NE(t_tb, t_tu);
    EXPECT_NE(f_tb, f_tu);
    EXPECT_NE(t_to1, t_to2);
    EXPECT_NE(f_to1, f_to2);

    // Aggregate tuple root shares across repeated sites.
    auto* tb_fn = find_defined_function_with_prefix(*m, "Main$tag_tup_bool_");
    ASSERT_NE(nullptr, tb_fn);
    std::set<llvm::Function*> tb_traces;
    std::set<llvm::Function*> tb_finishes;
    EXPECT_EQ(2u, find_helpers_in(*tb_fn, "gc_trace_frame", false, tb_traces));
    EXPECT_EQ(1u, tb_traces.size());
    EXPECT_EQ(2u,
      find_helpers_in(*tb_fn, "gc_finish_roots", true, tb_finishes));
    EXPECT_EQ(1u, tb_finishes.size());

    // Direct check of gentrace_type_same/hash on plain tuples whose element
    // union orders differ: non-associative order must not match, while
    // order-invariant union elements must match with equal hashes.
    reach_type_t* main_t = reach_type_name(compile->reach, "Main", &opt);
    ASSERT_NE(nullptr, main_t);
    reach_method_t* md1 = reach_method(main_t, TK_REF,
      stringtab(opt.strtab, "_tup_diff1"), NULL, &opt);
    reach_method_t* md2 = reach_method(main_t, TK_REF,
      stringtab(opt.strtab, "_tup_diff2"), NULL, &opt);
    reach_method_t* ms1 = reach_method(main_t, TK_REF,
      stringtab(opt.strtab, "_tup_same1"), NULL, &opt);
    reach_method_t* ms2 = reach_method(main_t, TK_REF,
      stringtab(opt.strtab, "_tup_same2"), NULL, &opt);
    ASSERT_NE(nullptr, md1);
    ASSERT_NE(nullptr, md2);
    ASSERT_NE(nullptr, ms1);
    ASSERT_NE(nullptr, ms2);
    EXPECT_FALSE(gentrace_type_same(compile, md1->params[0].ast,
      md2->params[0].ast));
    EXPECT_TRUE(gentrace_type_same(compile, ms1->params[0].ast,
      ms2->params[0].ast));
    EXPECT_EQ(gentrace_type_hash(compile, ms1->params[0].ast),
      gentrace_type_hash(compile, ms2->params[0].ast));
  }

  {
    SCOPED_TRACE("more_than_16_roots_pool_buffer");
    const char* src =
      "primitive Work\n"
      "  fun next(i: U64): U64 => i + 1\n"
      "  fun spin(n: U64): U64 =>\n"
      "    var i: U64 = 0\n"
      "    while i < n do i = next(i) end\n"
      "    i\n"
      "class Foo\n"
      "  var x: U64 = 1\n"
      "actor Main\n"
      "  var out: U64 = 0\n"
      "  new create(env: Env) => run()\n"
      "  be run() =>\n"
      "    let r0: Foo = Foo; let r1: Foo = Foo; let r2: Foo = Foo\n"
      "    let r3: Foo = Foo; let r4: Foo = Foo; let r5: Foo = Foo\n"
      "    let r6: Foo = Foo; let r7: Foo = Foo; let r8: Foo = Foo\n"
      "    let r9: Foo = Foo; let r10: Foo = Foo; let r11: Foo = Foo\n"
      "    let r12: Foo = Foo; let r13: Foo = Foo; let r14: Foo = Foo\n"
      "    let r15: Foo = Foo; let r16: Foo = Foo\n"
      "    Work.spin(1)\n"
      "    Work.spin(2)\n"
      "    var i: U64 = 0\n"
      "    while i < 2 do\n"
      "      out = out + r0.x + r1.x + r2.x + r3.x + r4.x + r5.x + r6.x +\n"
      "        r7.x + r8.x + r9.x + r10.x + r11.x + r12.x + r13.x + r14.x +\n"
      "        r15.x + r16.x\n"
      "      i = i + 1\n"
      "    end\n"
      "    while i < 4 do\n"
      "      out = out + r0.x + r1.x + r2.x + r3.x + r4.x + r5.x + r6.x +\n"
      "        r7.x + r8.x + r9.x + r10.x + r11.x + r12.x + r13.x + r14.x +\n"
      "        r15.x + r16.x\n"
      "      i = i + 1\n"
      "    end\n";

    opt.release = false;
    TEST_COMPILE(src);
    auto* m = llvm::unwrap(compile->module);
    auto* run = find_defined_function_with_prefix(*m, "Main$tag_run_");
    ASSERT_NE(nullptr, run);
    std::set<llvm::Function*> run_traces;
    std::set<llvm::Function*> run_finishes;
    EXPECT_EQ(2u, find_helpers_in(*run, "gc_trace_frame", false, run_traces));
    EXPECT_EQ(1u, run_traces.size());
    EXPECT_EQ(2u,
      find_helpers_in(*run, "gc_finish_roots", true, run_finishes));
    EXPECT_EQ(1u, run_finishes.size());
    ASSERT_EQ(1u, run_finishes.size());
    EXPECT_EQ(18u, (*run_finishes.begin())->arg_size());
  }

  {
    SCOPED_TRACE("multi_module_isolation");
    const char* other =
      "class Shared\n"
      "  var x: U64 = 0\n"
      "  fun next(i: U64): U64 => i + 1\n"
      "  fun ref work(n: U64): U64 =>\n"
      "    var i: U64 = 0\n"
      "    while i < n do i = next(i) end\n"
      "    x\n"
      "actor Other\n"
      "  var out: U64 = 0\n"
      "  be run() =>\n"
      "    let a: Shared = Shared\n"
      "    a.work(1)\n"
      "    a.work(2)\n"
      "    var i: U64 = 0\n"
      "    while i < 2 do out = out + a.x; i = i + 1 end\n"
      "    while i < 4 do out = out + a.x; i = i + 1 end\n";
    const char* src =
      "use \"other\"\n"
      "actor Main\n"
      "  var out: U64 = 0\n"
      "  new create(env: Env) => run(); Other.run()\n"
      "  be run() =>\n"
      "    let a: Shared = Shared\n"
      "    a.work(1)\n"
      "    a.work(2)\n"
      "    var i: U64 = 0\n"
      "    while i < 2 do out = out + a.x; i = i + 1 end\n"
      "    while i < 4 do out = out + a.x; i = i + 1 end\n";

    add_module("other", other);
    opt.release = false;
    TEST_COMPILE(src);
    ASSERT_GT(compile->per_module_count, 1u);

    size_t modules_with_run = 0;
    for(auto* m : program_modules(compile))
    {
      auto* run = find_defined_function_with_prefix(*m, "Main$tag_run_");
      if(run == nullptr)
        run = find_defined_function_with_prefix(*m, "other$Other$tag_run_");
      if(run == nullptr)
        continue;
      modules_with_run++;
      auto traces = count_helpers(*m, "gc_trace_frame");
      auto finishes = count_helpers(*m, "gc_finish_roots");
      EXPECT_EQ(1u, traces.size());
      EXPECT_EQ(1u, finishes.size());
      std::set<llvm::Function*> run_traces;
      std::set<llvm::Function*> run_finishes;
      EXPECT_EQ(2u, find_helpers_in(*run, "gc_trace_frame", false, run_traces));
      EXPECT_EQ(1u, run_traces.size());
      EXPECT_EQ(2u,
        find_helpers_in(*run, "gc_finish_roots", true, run_finishes));
      EXPECT_EQ(1u, run_finishes.size());
    }
    EXPECT_EQ(2u, modules_with_run);
  }
}


// The compiler leaves out the fields of a class with a type argument that isn't
// concrete where it has to be. A union of one class counts as concrete, also
// with an alias as a member.
TEST_F(CodegenTest, FieldsOfAClassWithAUnionOfOneClassAsTypeArgument)
{
  static const char* const args[] =
    { "(Two | C)", "(C | Two)", "(Two | Two)", "Two" };

  for(const char* arg : args)
  {
    SCOPED_TRACE(arg);
    TearDown();
    SetUp();
    std::string src = std::string(
      "class C\n"
      "  let n: U8 = 3\n"
      "type Two is (C | C)\n"
      "class Hold[X: C ref]\n"
      "  let g: X\n"
      "  new create(x: X) => g = x\n"
      "  fun ref later(): {ref(): U8} => {ref()(g) => g.n}\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let h = Hold[") + arg + "](C)\n"
      "    h.g.n\n"
      "    h.later()()\n";
    TEST_COMPILE(src.c_str());
  }
}

// The code to compare or match a tuple also handles the tuples in it, and each
// of those can be stored in place or as an object. One more level of nesting
// adds the code for one more tuple. It doesn't double the code.
TEST_F(CodegenTest, TupleCodeGrowsLinearlyWithNesting)
{
  // $T is a nested tuple type and $P a pattern for it. $U and $N have a union
  // at each level, $U with None and $N with NoSup. `name` is a part of the name
  // of the function to measure.
  struct
  {
    const char* name;
    const char* body;
  } const cases[] = {
    // Every reachable tuple type has an `__is` function.
    {"___is_", "  fun f(x: ($T | None)): Bool => x is None\n"},
    {"_f_",
      "  fun f(x: Any val): Bool =>\n"
      "    match x | $P => true else false end\n"},
    // The (Any val, U8) can match $T element by element.
    {"_f_",
      "  fun f(x: Any val): Bool =>\n"
      "    match x | let a: ($T | None) => a is None else f((x, U8(1))) end\n"},
    {"_f_",
      "  fun f(x: Any val): Bool =>\n"
      "    match x | let a: $U => a is None else false end\n"},
    // A value with a NoSup in its type isn't an Any, but it can match one.
    {"_f_",
      "  fun f(x: $N): Any val =>\n"
      "    match x | let a: Any val => a else None end\n"}
  };
  size_t const depths[2] = {4, 8};

  for(auto& c : cases)
  {
    SCOPED_TRACE(c.body);
    size_t largest[2] = {0, 0};

    for(size_t d = 0; d < 2; d++)
    {
      std::string value = "U8(1)";
      std::map<std::string, std::string> parts =
        {{"$T", "U8"}, {"$P", "let a: U8"}, {"$U", "U8"}, {"$N", "U8"}};

      for(size_t i = 0; i < depths[d]; i++)
      {
        value = "(" + value + ", U8(1))";
        parts["$T"] = "(" + parts["$T"] + ", U8)";
        parts["$P"] = "(" + parts["$P"] + ", _)";
        parts["$U"] = "((" + parts["$U"] + ", U8) | None)";
        parts["$N"] = "((" + parts["$N"] + ", U8) | NoSup)";
      }

      std::string body = c.body;

      for(auto& part : parts)
      {
        size_t at = body.find(part.first);

        if(at != std::string::npos)
          body.replace(at, part.first.size(), part.second);
      }

      std::string src =
        "class \\nosupertype\\ val NoSup\n"
        "  new val create() => None\n"
        "primitive P\n" + body +
        "actor Main\n"
        "  new create(env: Env) =>\n"
        "    P.f(" + value + ")\n";
      TearDown();
      SetUp();
      TEST_COMPILE(src.c_str());

      for(llvm::Function& f : *llvm::unwrap(compile->module))
      {
        if(f.getName().contains(c.name))
          largest[d] = std::max(largest[d], (size_t)f.getInstructionCount());
      }
    }

    EXPECT_GT(largest[0], (size_t)0);
    EXPECT_GT(largest[1], largest[0]);
    EXPECT_LT(largest[1], 3 * largest[0]);
  }
}
