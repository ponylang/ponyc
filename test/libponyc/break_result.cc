#include <gtest/gtest.h>
#include <platform.h>

#include <codegen/codegen.h>
#include <pass/expr.h>
#include <reach/reach.h>

#include <llvm-c/Core.h>

#include <string>
#include <vector>

#include "util.h"


#define TEST_COMPILE(src) DO(test_compile(src, "ir"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define TEST_ERRORS_2(src, err1, err2) \
  { const char* errs[] = {err1, err2, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }

#define TEST_ERRORS_3(src, err1, err2, err3) \
  { const char* errs[] = {err1, err2, err3, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }


class BreakResultTest : public PassTest
{
protected:
  bool reach_has_union_of(const char* a_name, const char* b_name)
  {
    const char* a = stringtab(opt.strtab, a_name);
    const char* b = stringtab(opt.strtab, b_name);
    size_t i = HASHMAP_BEGIN;
    reach_type_t* t;

    while((t = reach_types_next(&compile->reach->types, &i)) != NULL)
    {
      if(t->underlying != TK_UNIONTYPE)
        continue;

      bool has_a = false;
      bool has_b = false;

      for(ast_t* m = ast_child(t->ast); m != NULL; m = ast_sibling(m))
      {
        if(ast_id(m) != TK_NOMINAL)
          continue;

        const char* name = ast_name(ast_childidx(m, 1));
        if(name == a)
          has_a = true;
        else if(name == b)
          has_b = true;
      }

      if(has_a && has_b)
        return true;
    }

    return false;
  }

  void expect_pony_create_no_inc_rc(const char* name_substr, bool expected)
  {
    LLVMValueRef target_fn = NULL;

    for(LLVMValueRef fn = LLVMGetFirstFunction(compile->module);
      fn != NULL; fn = LLVMGetNextFunction(fn))
    {
      size_t len = 0;
      const char* name = LLVMGetValueName2(fn, &len);
      if((name != NULL) && (std::string(name, len).find(name_substr) !=
        std::string::npos))
      {
        target_fn = fn;
        break;
      }
    }

    ASSERT_NE(target_fn, (LLVMValueRef)NULL);

    size_t count = 0;
    for(LLVMBasicBlockRef b = LLVMGetFirstBasicBlock(target_fn); b != NULL;
      b = LLVMGetNextBasicBlock(b))
    {
      for(LLVMValueRef inst = LLVMGetFirstInstruction(b); inst != NULL;
        inst = LLVMGetNextInstruction(inst))
      {
        if(LLVMGetInstructionOpcode(inst) != LLVMCall)
          continue;

        LLVMValueRef callee = LLVMGetCalledValue(inst);
        size_t len = 0;
        const char* callee_name = LLVMGetValueName2(callee, &len);
        if((callee_name == NULL) ||
          (std::string(callee_name, len) != "pony_create"))
          continue;

        count++;
        ASSERT_EQ(LLVMGetNumArgOperands(inst), 3);
        LLVMValueRef arg = LLVMGetOperand(inst, 2);
        ASSERT_NE(LLVMIsAConstantInt(arg), (LLVMValueRef)NULL);
        EXPECT_EQ(LLVMConstIntGetZExtValue(arg), expected ? 1ULL : 0ULL);
      }
    }

    EXPECT_EQ(count, (size_t)1);
  }

  static void collect_nodes(ast_t* node, token_id id,
    std::vector<ast_t*>& out)
  {
    if(node == NULL)
      return;

    if(ast_id(node) == id)
      out.push_back(node);

    for(ast_t* c = ast_child(node); c != NULL; c = ast_sibling(c))
      collect_nodes(c, id, out);
  }
};


TEST_F(BreakResultTest, StructUnionBreakInDiscardedWhile)
{
  const char* src =
    "struct S\n"
    "  var v: U32 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    while c do\n"
    "      break if c then S else U32(0) end\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, StructUnionBreakInUsedWhile)
{
  const char* src =
    "struct S\n"
    "  var v: U32 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    let r = while c do\n"
    "      break if c then S else U32(0) end\n"
    "    end\n"
    "    None";

  TEST_ERRORS_1(src, "and a struct can't be a member of a union type");
}

TEST_F(BreakResultTest, StructUnionBreakInDiscardedRepeat)
{
  const char* src =
    "struct S\n"
    "  var v: U32 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    repeat\n"
    "      break if c then S else U32(0) end\n"
    "    until true end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, StructUnionBreakInUsedRepeat)
{
  const char* src =
    "struct S\n"
    "  var v: U32 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    let r = repeat\n"
    "      break if c then S else U32(0) end\n"
    "    until true end\n"
    "    None";

  TEST_ERRORS_1(src, "and a struct can't be a member of a union type");
}

TEST_F(BreakResultTest, StructUnionBreakInDiscardedFor)
{
  const char* src =
    "struct S\n"
    "  var v: U32 = 0\n"
    "class Iter\n"
    "  fun has_next(): Bool => true\n"
    "  fun ref next(): U32 ? =>\n"
    "    if false then error end\n"
    "    1\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    for i in Iter do\n"
    "      break if c then S else U32(0) end\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, StructUnionBreakInUsedFor)
{
  const char* src =
    "struct S\n"
    "  var v: U32 = 0\n"
    "class Iter\n"
    "  fun has_next(): Bool => true\n"
    "  fun ref next(): U32 ? =>\n"
    "    if false then error end\n"
    "    1\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    let r = for i in Iter do\n"
    "      break if c then S else U32(0) end\n"
    "    end\n"
    "    None";

  TEST_ERRORS_1(src, "and a struct can't be a member of a union type");
}

TEST_F(BreakResultTest, StructUnionBreakInBehaviour)
{
  const char* src =
    "struct S\n"
    "  var v: U32 = 0\n"
    "actor Main\n"
    "  new create(env: Env) => go(true)\n"
    "  be go(c: Bool) =>\n"
    "    while c do\n"
    "      break if c then S else U32(0) end\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, StructUnionBreakInNonNumericNew)
{
  const char* src =
    "struct S\n"
    "  var v: U32 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    while c do\n"
    "      break if c then S else U32(0) end\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, StructUnionBreakInTryThen)
{
  const char* src =
    "struct S\n"
    "  var v: U32 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    let r: (U32 | None) = try\n"
    "      U32(1)\n"
    "    then\n"
    "      while c do\n"
    "        break if c then S else U32(0) end\n"
    "      end\n"
    "    end";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, BareLambdaUnionBreakInDiscardedWhile)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    while c do\n"
    "      break if c then @{() => None} else @{(x: U32) => None} end\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, BareLambdaUnionBreakInUsedWhile)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    let r = while c do\n"
    "      break if c then @{() => None} else @{(x: U32) => None} end\n"
    "    end\n"
    "    None";

  TEST_ERRORS_1(src,
    "the branches of this expression have different bare lambda types");
}

TEST_F(BreakResultTest, BareLambdaUnionBreakInWhileCondition)
{
  // The break's value is the loop's, so its branches can have different types
  // that both fit the type of f.
  const char* src =
    "trait T\n"
    "class A is T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    let f: @{(A): T} =\n"
    "      while\n"
    "        if c then\n"
    "          break if c then @{(x: A): A => x} else @{(x: T): A => A} end\n"
    "        else\n"
    "          false\n"
    "        end\n"
    "      do\n"
    "        @{(x: A): T => x}\n"
    "      else\n"
    "        @{(x: A): T => x}\n"
    "      end\n"
    "    None\n";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, BareLambdaUnionBreakInRepeatCondition)
{
  // As in the condition of a while loop.
  const char* src =
    "trait T\n"
    "class A is T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    let f: @{(A): T} =\n"
    "      repeat\n"
    "        @{(x: A): T => x}\n"
    "      until\n"
    "        if c then\n"
    "          break if c then @{(x: A): A => x} else @{(x: T): A => A} end\n"
    "        else\n"
    "          true\n"
    "        end\n"
    "      else\n"
    "        @{(x: A): T => x}\n"
    "      end\n"
    "    None\n";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, BareLambdaUnionBreakInElseOfInnerLoop)
{
  // A break in a loop's else clause gives the value of the loop around it.
  const char* src =
    "trait T\n"
    "class A is T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    let f: @{(A): T} =\n"
    "      while c do\n"
    "        while c do\n"
    "          c = false\n"
    "        else\n"
    "          break if c then @{(x: A): A => x} else @{(x: T): A => A} end\n"
    "        end\n"
    "        @{(x: A): T => x}\n"
    "      else\n"
    "        @{(x: A): T => x}\n"
    "      end\n"
    "    None\n";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, UninitializedVarAssignBreakInDiscardedWhile)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    var x: U32\n"
    "    while c do\n"
    "      break (x = 1)\n"
    "    else\n"
    "      x = 0\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, UninitializedVarAssignBreakInUsedWhile)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    var x: U32\n"
    "    let r = while c do\n"
    "      break (x = 1)\n"
    "    else\n"
    "      x = 0\n"
    "      U32(0)\n"
    "    end\n"
    "    None";

  TEST_ERRORS_2(src,
    "can't use an undefined variable in an expression",
    "left side must be something that can be assigned to");
}

TEST_F(BreakResultTest, ConsumedVarAssignBreakInDiscardedRepeat)
{
  const char* src =
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var x: C iso = C\n"
    "    let y: C iso = consume x\n"
    "    repeat\n"
    "      break (x = C)\n"
    "    until true end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, ConsumedVarAssignBreakInUsedRepeat)
{
  const char* src =
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var x: C iso = C\n"
    "    let y: C iso = consume x\n"
    "    let r = repeat\n"
    "      break (x = C)\n"
    "    until true end\n"
    "    None";

  TEST_ERRORS_2(src,
    "can't use a consumed local or field in an expression",
    "left side must be something that can be assigned to");
}

TEST_F(BreakResultTest, ShortCircuitUninitializedVarBreakInDiscardedWhile)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    var x: U32\n"
    "    let b = c and ((x = 0); true)\n"
    "    while c do\n"
    "      break (x = 1)\n"
    "    else\n"
    "      x = 2\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, ShortCircuitUninitializedVarBreakInUsedWhile)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    var x: U32\n"
    "    let b = c and ((x = 0); true)\n"
    "    let r = while c do\n"
    "      break (x = 1)\n"
    "    else\n"
    "      x = 2\n"
    "      U32(0)\n"
    "    end\n"
    "    None";

  TEST_ERRORS_1(src, "can't use an undefined variable in an expression");
}

TEST_F(BreakResultTest, ShortCircuitConsumedVarBreakInDiscardedWhile)
{
  const char* src =
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    var x: C iso = C\n"
    "    let y: C iso = consume x\n"
    "    let b = c and ((x = C); true)\n"
    "    while c do\n"
    "      break (x = C)\n"
    "    else\n"
    "      x = C\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, ShortCircuitConsumedVarBreakInUsedWhile)
{
  const char* src =
    "class C\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    var x: C iso = C\n"
    "    let y: C iso = consume x\n"
    "    let b = c and ((x = C); true)\n"
    "    let r = while c do\n"
    "      break (x = C)\n"
    "    else\n"
    "      x = C\n"
    "      None\n"
    "    end\n"
    "    None";

  TEST_ERRORS_1(src,
    "can't use a consumed local or field in an expression");
}

TEST_F(BreakResultTest, ShortCircuitIncompleteThisBreakTargetsOuterDiscarded)
{
  const char* src =
    "class C\n"
    "  var s: U32\n"
    "  new create(b: Bool) =>\n"
    "    let ok = b and ((s = 1); true)\n"
    "    while b do\n"
    "      let inner = while false do\n"
    "        U32(1)\n"
    "      else\n"
    "        break this\n"
    "      end\n"
    "    end\n"
    "    s = 2\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C(true)";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, ShortCircuitIncompleteThisBreakTargetsOuterUsed)
{
  const char* src =
    "class C\n"
    "  var s: U32\n"
    "  new create(b: Bool) =>\n"
    "    let ok = b and ((s = 1); true)\n"
    "    let r = while b do\n"
    "      while false do\n"
    "        None\n"
    "      else\n"
    "        break this\n"
    "      end\n"
    "      None\n"
    "    end\n"
    "    s = 2\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C(true)";

  TEST_ERRORS_1(src,
    "can't use 'this' before all fields are defined");
}

TEST_F(BreakResultTest, LetDeclBreakInDiscardedWhile)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    while c do\n"
    "      break (let x: U32 = 1)\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, LetDeclBreakInUsedWhile)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    let r = while c do\n"
    "      break (let x: U32 = 1)\n"
    "    end\n"
    "    None";

  TEST_ERRORS_1(src,
    "the left side is undefined but its value is used");
}

TEST_F(BreakResultTest, TupleAssignWithDontcareBreakInDiscardedWhile)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    var x: U32\n"
    "    while c do\n"
    "      break ((x, _) = (U32(1), U32(2)))\n"
    "    else\n"
    "      x = 0\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, TupleAssignWithDontcareBreakInUsedWhile)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    var x: U32 = 0\n"
    "    let r = while c do\n"
    "      break ((x, _) = (U32(1), U32(2)))\n"
    "    end\n"
    "    None";

  TEST_ERRORS_1(src, "can't read from '_'");
}

TEST_F(BreakResultTest, DontcareBreakInDiscardedWhile)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    while true do\n"
    "      break _\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, DontcareBreakInDiscardedRepeat)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    repeat\n"
    "      break _\n"
    "    until true end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, DontcareBreakInDiscardedRecover)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    recover val\n"
    "      while true do\n"
    "        break _\n"
    "      end\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, DontcareBreakInUsedWhile)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let r = while true do\n"
    "      break _\n"
    "    end\n"
    "    None";

  TEST_ERRORS_1(src, "can't read from '_'");
}

TEST_F(BreakResultTest, IftypeNarrowedBreakInDiscardedWhile)
{
  const char* src =
    "class val Inc[B: U8 val]\n"
    "  new val create(b: B) => None\n"
    "primitive P\n"
    "  fun make[B: (U8 | U16)](b: B, c: Bool) =>\n"
    "    while c do\n"
    "      break iftype B <: U8 then Inc[B](b) else None end\n"
    "    end\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.make[U8](4, true)\n"
    "    P.make[U16](4, true)";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, IftypeNarrowedBreakInUsedWhile)
{
  const char* src =
    "class val Inc[B: U8 val]\n"
    "  new val create(b: B) => None\n"
    "primitive P\n"
    "  fun make[B: (U8 | U16)](b: B, c: Bool): Any val =>\n"
    "    while c do\n"
    "      break iftype B <: U8 then Inc[B](b) else None end\n"
    "    end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.make[U8](4, true)\n"
    "    P.make[U16](4, true)";

  TEST_ERRORS_1(src,
    "this value is used outside the iftype, but its type is valid only "
    "where the iftype's condition holds");
}

TEST_F(BreakResultTest, AutoRecoverCallBreakInDiscardedWhile)
{
  const char* src =
    "class Box\n"
    "  fun ref self(): Box ref => this\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Box iso = Box\n"
    "    var c: Bool = true\n"
    "    while c do\n"
    "      break b.self()\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, AutoRecoverCallBreakInUsedWhile)
{
  const char* src =
    "class Box\n"
    "  fun ref self(): Box ref => this\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let b: Box iso = Box\n"
    "    var c: Bool = true\n"
    "    let r = while c do\n"
    "      break b.self()\n"
    "    end\n"
    "    None";

  TEST_ERRORS_1(src,
    "receiver type is not a subtype of target type");
}

TEST_F(BreakResultTest, StructProvidedThisChainBreakInDiscardedWhile)
{
  const char* src =
    "trait T\n"
    "  fun tag helper() => None\n"
    "  fun tag run(c: Bool) =>\n"
    "    while c do\n"
    "      break this.>helper()\n"
    "    end\n"
    "    None\n"
    "struct S is T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    S.run(true)";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, StructProvidedThisChainBreakInUsedWhile)
{
  const char* src =
    "trait T\n"
    "  fun tag helper() => None\n"
    "  fun tag run(c: Bool) =>\n"
    "    let r = while c do\n"
    "      break this.>helper()\n"
    "    end\n"
    "    None\n"
    "struct S is T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    S.run(true)";

  TEST_ERRORS_1(src,
    "a struct can't inherit a method that uses 'this' as a value");
}

TEST_F(BreakResultTest, ReachSkipsDiscardedBreakUnion)
{
  const char* src =
    "class A\n"
    "class B\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    while c do\n"
    "      break if c then A else B end\n"
    "    end\n"
    "    None";

  DO(test_compile(src, "reach"));
  EXPECT_FALSE(reach_has_union_of("A", "B"));
}

TEST_F(BreakResultTest, ReachIncludesUsedBreakUnion)
{
  const char* src =
    "class A\n"
    "class B\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    let r = while c do\n"
    "      break if c then A else B end\n"
    "    end\n"
    "    None";

  DO(test_compile(src, "reach"));
  EXPECT_TRUE(reach_has_union_of("A", "B"));
}

TEST_F(BreakResultTest, CodegenNoIncRcActorBreakInDiscardedWhile)
{
  const char* src =
    "actor Child\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) => run(true)\n"
    "  fun run(c: Bool) =>\n"
    "    while c do\n"
    "      break Child\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src);
  DO(expect_pony_create_no_inc_rc("Main_box_run", true));
}

TEST_F(BreakResultTest, CodegenIncRcActorBreakInUsedWhile)
{
  const char* src =
    "actor Child\n"
    "  new create() => None\n"
    "actor Main\n"
    "  new create(env: Env) => run(true)\n"
    "  fun run(c: Bool) =>\n"
    "    let a = while c do\n"
    "      break Child\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src);
  DO(expect_pony_create_no_inc_rc("Main_box_run", false));
}

TEST_F(BreakResultTest, CodegenDiscardedBreakWithTryThenAndWithCleanup)
{
  const char* src =
    "class Res\n"
    "  fun tag dispose() => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    var x: U32\n"
    "    while c do\n"
    "      with r = Res do\n"
    "        try\n"
    "          if false then error end\n"
    "          break (x = 1)\n"
    "        else\n"
    "          x = 2\n"
    "        then\n"
    "          None\n"
    "        end\n"
    "      end\n"
    "    else\n"
    "      x = 0\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, BreakInInnerUsedLoopElseTargetsOuterDiscardedLoop)
{
  const char* src =
    "struct S\n"
    "  var v: U32 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    while c do\n"
    "      let r = while false do\n"
    "        U32(1)\n"
    "      else\n"
    "        break if c then S else U32(0) end\n"
    "      end\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, BreakInInnerDiscardedLoopElseTargetsOuterUsedLoop)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    let r = while c do\n"
    "      while false do\n"
    "        None\n"
    "      else\n"
    "        break _\n"
    "      end\n"
    "      U32(1)\n"
    "    end\n"
    "    None";

  TEST_ERRORS_1(src, "can't read from '_'");
}

TEST_F(BreakResultTest, BreakInInnerUsedRepeatElseTargetsOuterDiscardedLoop)
{
  const char* src =
    "struct S\n"
    "  var v: U32 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    while c do\n"
    "      let r = repeat\n"
    "        if c then continue end\n"
    "        U32(1)\n"
    "      until true\n"
    "      else\n"
    "        break if c then S else U32(0) end\n"
    "      end\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, BreakInInnerDiscardedRepeatElseTargetsOuterUsedLoop)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    let r = while c do\n"
    "      repeat\n"
    "        if c then continue end\n"
    "        None\n"
    "      until true\n"
    "      else\n"
    "        break _\n"
    "      end\n"
    "      U32(1)\n"
    "    end\n"
    "    None";

  TEST_ERRORS_1(src, "can't read from '_'");
}

TEST_F(BreakResultTest, BreakInNonFinalSeqTargetsEnclosingUsedLoop)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    let r = while c do\n"
    "      if c then break _ end\n"
    "      U32(1)\n"
    "    else\n"
    "      U32(2)\n"
    "    end\n"
    "    None";

  TEST_ERRORS_1(src, "can't read from '_'");
}

TEST_F(BreakResultTest, BreakInTryThenTargetsEnclosingUsedLoop)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    let r = while c do\n"
    "      try\n"
    "        U32(1)\n"
    "      then\n"
    "        if c then break _ end\n"
    "      end\n"
    "    else\n"
    "      U32(2)\n"
    "    end\n"
    "    None";

  TEST_ERRORS_1(src, "can't read from '_'");
}

TEST_F(BreakResultTest, BreakInWhileCondDiscarded)
{
  const char* src =
    "struct S\n"
    "  var v: U32 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    while if c then break if c then S else U32(0) end else false end do\n"
    "      None\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, BreakInWhileCondUsed)
{
  const char* src =
    "struct S\n"
    "  var v: U32 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    let r = while\n"
    "      if c then break if c then S else U32(0) end else false end\n"
    "    do\n"
    "      U32(1)\n"
    "    end\n"
    "    None";

  TEST_ERRORS_1(src, "and a struct can't be a member of a union type");
}

TEST_F(BreakResultTest, BreakInRepeatCondDiscarded)
{
  const char* src =
    "struct S\n"
    "  var v: U32 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    repeat\n"
    "      None\n"
    "    until\n"
    "      if c then break if c then S else U32(0) end else true end\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, BreakInRepeatCondUsed)
{
  const char* src =
    "struct S\n"
    "  var v: U32 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    let r = repeat\n"
    "      U32(1)\n"
    "    until\n"
    "      if c then break if c then S else U32(0) end else true end\n"
    "    end\n"
    "    None";

  TEST_ERRORS_1(src, "and a struct can't be a member of a union type");
}

TEST_F(BreakResultTest, BreakInLambdaCaptureTargetsOuterDiscardedLoop)
{
  const char* src =
    "struct S\n"
    "  var v: U32 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    while c do\n"
    "      let f = {()(a: U32 =\n"
    "        (if c then break if c then S else U32(0) end else U32(0) end)\n"
    "      ) => a}\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, BreakInLambdaCaptureTargetsOuterUsedLoop)
{
  const char* src =
    "struct S\n"
    "  var v: U32 = 0\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    let r = while c do\n"
    "      let f = {()(a: U32 =\n"
    "        (if c then break if c then S else U32(0) end else U32(0) end)\n"
    "      ) => a}\n"
    "      U32(1)\n"
    "    end\n"
    "    None";

  TEST_ERRORS_1(src, "and a struct can't be a member of a union type");
}

TEST_F(BreakResultTest, BreakInNonActorObjectFieldTargetsOuterDiscardedLoop)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    var y: U32\n"
    "    while c do\n"
    "      let o = object\n"
    "        let x: U32 = (if c then break (y = 1) else y = 0; U32(0) end)\n"
    "      end\n"
    "    else\n"
    "      y = 0\n"
    "    end\n"
    "    None";

  TEST_COMPILE(src);
}

TEST_F(BreakResultTest, BreakInNonActorObjectFieldTargetsOuterUsedLoop)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    var y: U32\n"
    "    let r = while c do\n"
    "      let o = object\n"
    "        let x: U32 = (if c then break (y = 1) else U32(0) end)\n"
    "      end\n"
    "      U32(1)\n"
    "    end\n"
    "    None";

  TEST_ERRORS_2(src,
    "can't use an undefined variable in an expression",
    "left side must be something that can be assigned to");
}

TEST_F(BreakResultTest, InvalidBreakOutsideLoop)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var y: U32\n"
    "    break (y = 1)";

  TEST_ERRORS_3(src,
    "can't use an undefined variable in an expression",
    "left side must be something that can be assigned to",
    "must be in a loop");
}

TEST_F(BreakResultTest, InvalidBreakInLambdaBodyInsideDiscardedLoop)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    while c do\n"
    "      let f = {() =>\n"
    "        var y: U32\n"
    "        break (y = 1)\n"
    "      }\n"
    "    end\n"
    "    None";

  TEST_ERRORS_3(src,
    "can't use an undefined variable in an expression",
    "left side must be something that can be assigned to",
    "must be in a loop");
}

TEST_F(BreakResultTest, InvalidBreakInBareLambdaBodyInsideDiscardedLoop)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    while c do\n"
    "      let f = @{() =>\n"
    "        var y: U32\n"
    "        break (y = 1)\n"
    "      }\n"
    "    end\n"
    "    None";

  TEST_ERRORS_3(src,
    "can't use an undefined variable in an expression",
    "left side must be something that can be assigned to",
    "must be in a loop");
}

TEST_F(BreakResultTest, InvalidBreakInLambdaDefaultParamInsideDiscardedLoop)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    while c do\n"
    "      let f = {(a: U32 =\n"
    "        (var y: U32; if true then break (y = 1) else y = 0; U32(0) end)\n"
    "      ) => a}\n"
    "    end\n"
    "    None";

  TEST_ERRORS_3(src,
    "can't use an undefined variable in an expression",
    "left side must be something that can be assigned to",
    "must be in a loop");
}

TEST_F(BreakResultTest, InvalidBreakInObjectMethodInsideDiscardedLoop)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    while c do\n"
    "      let o = object\n"
    "        fun apply() =>\n"
    "          var y: U32\n"
    "          break (y = 1)\n"
    "      end\n"
    "    end\n"
    "    None";

  TEST_ERRORS_3(src,
    "can't use an undefined variable in an expression",
    "left side must be something that can be assigned to",
    "must be in a loop");
}

TEST_F(BreakResultTest, InvalidBreakInActorLiteralFieldInsideDiscardedLoop)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    while c do\n"
    "      let a = object\n"
    "        let x: U32 = (\n"
    "          var y: U32\n"
    "          if true then break (y = 1) else y = 0; U32(0) end)\n"
    "        be foo() => None\n"
    "      end\n"
    "    end\n"
    "    None";

  TEST_ERRORS_3(src,
    "can't use an undefined variable in an expression",
    "left side must be something that can be assigned to",
    "must be in a loop");
}

TEST_F(BreakResultTest, BreakTargetLoopPreLoweringBoundaries)
{
  const char* src =
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    var c: Bool = true\n"
    "    while c do\n"
    "      let f1 = {() => break U32(1)}\n"
    "      let f2 = {(a: U32 =\n"
    "        (if true then break U32(2) else U32(0) end)) => a}\n"
    "      let f3 = @{() => break U32(3)}\n"
    "      let o1 = object\n"
    "        fun apply() => break U32(4)\n"
    "      end\n"
    "      let a1 = object\n"
    "        let x: U32 = (if true then break U32(5) else U32(0) end)\n"
    "        be foo() => None\n"
    "      end\n"
    "      let f4 = {()(cap: U32 =\n"
    "        (if c then break U32(6) else U32(0) end)\n"
    "      ) => cap}\n"
    "      let o2 = object\n"
    "        let x: U32 = (if c then break U32(7) else U32(0) end)\n"
    "      end\n"
    "    end";

  DO(test_compile(src, "sugar"));

  std::vector<ast_t*> loops;
  collect_nodes(module, TK_WHILE, loops);
  ASSERT_EQ(loops.size(), (size_t)1);
  ast_t* outer_while = loops[0];

  std::vector<ast_t*> breaks;
  collect_nodes(outer_while, TK_BREAK, breaks);
  ASSERT_EQ(breaks.size(), (size_t)7);

  EXPECT_EQ(break_target_loop(breaks[0]), (ast_t*)NULL);
  EXPECT_EQ(break_target_loop(breaks[1]), (ast_t*)NULL);
  EXPECT_EQ(break_target_loop(breaks[2]), (ast_t*)NULL);
  EXPECT_EQ(break_target_loop(breaks[3]), (ast_t*)NULL);
  EXPECT_EQ(break_target_loop(breaks[4]), (ast_t*)NULL);
  EXPECT_EQ(break_target_loop(breaks[5]), outer_while);
  EXPECT_EQ(break_target_loop(breaks[6]), outer_while);
}
