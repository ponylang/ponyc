#include <gtest/gtest.h>
#include <platform.h>
#include <codegen/codegen.h>
#include <codegen/genexe.h>
#include <codegen/genfun.h>
#include <codegen/genname.h>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>

#include "util.h"

#define TEST_COMPILE(src) DO(test_compile(src, "ir"))

#define TEST_ERRORS_1(src, err1) \
  { const char* errs[] = {err1, NULL}; \
    DO(test_expected_errors(src, "ir", errs)); }


class CodegenFFITest : public PassTest
{
protected:
  // Runs check on each call of `name` that passes `arg_count` arguments. ponyc
  // can make several copies of the method that has the call.
  void for_calls(const char* name, unsigned arg_count,
    std::function<void(LLVMValueRef)> check)
  {
    LLVMValueRef function = LLVMGetNamedFunction(compile->module, name);
    ASSERT_NE(function, nullptr);
    unsigned found = 0;

    for(LLVMUseRef use = LLVMGetFirstUse(function); use != nullptr;
      use = LLVMGetNextUse(use))
    {
      LLVMValueRef call = LLVMGetUser(use);

      if((LLVMIsACallInst(call) != nullptr) &&
        (LLVMGetCalledValue(call) == function) &&
        (LLVMGetNumArgOperands(call) == arg_count))
      {
        found++;
        check(call);
      }
    }

    EXPECT_GT(found, 0u);
  }
};

struct FFIExtensionTarget
{
  const char* triple;
  bool riscv;
  bool rv64;
};

class CodegenFFIExtensionTest : public CodegenFFITest,
  public testing::WithParamInterface<FFIExtensionTarget>
{
protected:
  void SetUp() override
  {
    CodegenFFITest::SetUp();
    codegen_pass_cleanup(&opt);
    opt.triple = const_cast<char*>(GetParam().triple);
    ASSERT_TRUE(codegen_pass_init(&opt));
  }

  // Returns `z` if a Pony function that C can call has zeroext on its result,
  // `s` for signext and `-` for neither. The function must not rely on C to
  // extend its parameters.
  char pony_result_extension(LLVMValueRef function)
  {
    unsigned zeroext = LLVMGetEnumAttributeKindForName("zeroext", 7);
    unsigned signext = LLVMGetEnumAttributeKindForName("signext", 7);

    for(unsigned i = 1; i <= LLVMCountParams(function); i++)
    {
      EXPECT_EQ(LLVMGetEnumAttributeAtIndex(function, i, zeroext), nullptr);
      EXPECT_EQ(LLVMGetEnumAttributeAtIndex(function, i, signext), nullptr);
    }

    if(LLVMGetEnumAttributeAtIndex(function, LLVMAttributeReturnIndex, zeroext))
      return 'z';

    if(LLVMGetEnumAttributeAtIndex(function, LLVMAttributeReturnIndex, signext))
      return 's';

    return '-';
  }

  // `extensions` has a character for the result and for each parameter: `z` for
  // zeroext, `s` for signext and `-` for neither. A variadic call has an `I8`
  // after the parameters, which C gets as an int. Only RISC-V has extensions on
  // the declaration, and on the result of a call.
  void check_extensions(const char* name, const char* extensions,
    unsigned call_count, unsigned variadic_call_count = 0)
  {
    SCOPED_TRACE(name);
    LLVMValueRef function = LLVMGetNamedFunction(compile->module, name);
    ASSERT_NE(function, nullptr);
    bool riscv = GetParam().riscv;
    unsigned zeroext = LLVMGetEnumAttributeKindForName("zeroext", 7);
    unsigned signext = LLVMGetEnumAttributeKindForName("signext", 7);
    unsigned param_count = LLVMCountParams(function);
    ASSERT_EQ(std::strlen(extensions), param_count + 1);

    for(unsigned index = 0; index <= param_count; index++)
    {
      SCOPED_TRACE(index);
      EXPECT_EQ(LLVMGetEnumAttributeAtIndex(function, index, zeroext) != nullptr,
        riscv && (extensions[index] == 'z'));
      EXPECT_EQ(LLVMGetEnumAttributeAtIndex(function, index, signext) != nullptr,
        riscv && (extensions[index] == 's'));
    }

    unsigned calls = 0;
    unsigned variadic_calls = 0;
    for(LLVMUseRef use = LLVMGetFirstUse(function); use != nullptr;
      use = LLVMGetNextUse(use))
    {
      LLVMValueRef call = LLVMGetUser(use);
      if(LLVMIsACallInst(call) == nullptr || LLVMGetCalledValue(call) != function)
        continue;

      calls++;
      unsigned arg_count = LLVMGetNumArgOperands(call);
      if(arg_count > param_count)
      {
        variadic_calls++;
        ASSERT_EQ(arg_count, param_count + 1);
        EXPECT_EQ(LLVMTypeOf(LLVMGetOperand(call, param_count)), compile->i32);
      }
      for(unsigned index = 0; index <= arg_count; index++)
      {
        SCOPED_TRACE(index);
        char extension = index <= param_count ? extensions[index] :
          (GetParam().rv64 ? 's' : '-');

        if((index == 0) && !riscv)
          extension = '-';

        EXPECT_EQ(LLVMGetCallSiteEnumAttribute(call, index, zeroext) != nullptr,
          extension == 'z');
        EXPECT_EQ(LLVMGetCallSiteEnumAttribute(call, index, signext) != nullptr,
          extension == 's');
      }
    }
    EXPECT_EQ(calls, call_count);
    EXPECT_EQ(variadic_calls, variadic_call_count);
  }
};

INSTANTIATE_TEST_SUITE_P(Target, CodegenFFIExtensionTest, testing::Values(
  FFIExtensionTarget{"riscv32-unknown-linux-gnu", true, false},
  FFIExtensionTarget{"riscv64-unknown-linux-gnu", true, true},
  FFIExtensionTarget{"x86_64-unknown-linux-gnu", false, false},
  FFIExtensionTarget{"x86_64-pc-windows-msvc", false, false},
  FFIExtensionTarget{"armv7-unknown-linux-gnueabihf", false, false},
  FFIExtensionTarget{"arm64-apple-macosx", false, false}));

TEST_P(CodegenFFIExtensionTest, FixedIntegerParametersAndResults)
{
  const char* src =
    "use @ffi_scalar[U16](a: U8, b: I8, c: U16, d: I16, e: Bool, "
      "f: U32, g: I32, h: U64, ...)\n"
    "use @ffi_signed[I16]()\n"
    "use @ffi_width_override[U16]()\n"
    "use @\"llvm.bswap.i16\"[U16](value: U16)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @ffi_scalar[I16](1, -2, 3, -4, true, 5, -6, 7, I8(-1))\n"
    "    @ffi_scalar(1, -2, 3, -4, false, 5, -6, 7)\n"
    "    @ffi_signed()\n"
    "    @ffi_width_override[U8]()\n"
    "    @\"llvm.bswap.i16\"(U16(0x1234))";

  TEST_COMPILE(src);

  check_extensions("ffi_scalar", GetParam().rv64 ? "zzszszss-" : "zzszsz---", 2,
    1);
  check_extensions("ffi_signed", "s", 1);
  check_extensions("ffi_width_override", "-", 1);
  check_extensions("llvm.bswap.i16", "--", 1);
}

TEST_P(CodegenFFIExtensionTest, VariadicArgumentsArePromoted)
{
  const char* src =
    "use @ffi_variadic[None](count: I32, ...)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    call(true, 1, 2, 3, 4, 5, 6, 7, 8)\n"
    "  fun call(a: Bool, b: U8, c: I8, d: U16, e: I16, f: F32, g: U32,\n"
    "    h: U64, i: F64)\n"
    "  =>\n"
    "    @ffi_variadic(9, a, b, c, d, e, f, g, h, i)";

  TEST_COMPILE(src);

  // LLVMRet stands for a value that isn't converted.
  const struct
  {
    LLVMTypeRef type;
    LLVMOpcode conversion;
  } expected[] = {
    {compile->i32, LLVMZExt},
    {compile->i32, LLVMZExt},
    {compile->i32, LLVMSExt},
    {compile->i32, LLVMZExt},
    {compile->i32, LLVMSExt},
    {compile->f64, LLVMFPExt},
    {compile->i32, LLVMRet},
    {compile->i64, LLVMRet},
    {compile->f64, LLVMRet}};

  unsigned zeroext = LLVMGetEnumAttributeKindForName("zeroext", 7);
  unsigned signext = LLVMGetEnumAttributeKindForName("signext", 7);

  DO(for_calls("ffi_variadic", 10, [&](LLVMValueRef call)
  {
    for(unsigned i = 0; i < 9; i++)
    {
      SCOPED_TRACE(i);
      LLVMValueRef arg = LLVMGetOperand(call, i + 1);
      EXPECT_EQ(LLVMTypeOf(arg), expected[i].type);

      LLVMOpcode opcode = (LLVMIsACastInst(arg) != nullptr) ?
        LLVMGetInstructionOpcode(arg) : LLVMRet;
      EXPECT_EQ(opcode, expected[i].conversion);

      // 64-bit RISC-V sign-extends each int to 64 bits, even an unsigned one.
      EXPECT_EQ(LLVMGetCallSiteEnumAttribute(call, i + 2, zeroext), nullptr);
      EXPECT_EQ(LLVMGetCallSiteEnumAttribute(call, i + 2, signext) != nullptr,
        GetParam().rv64 && (expected[i].type == compile->i32));
    }
  }));
}

// ponyc generates the default argument in the module of the method's caller,
// where the C function already comes from a declaration that has `...` for the
// F32. The declaration of the call itself says that C takes an F32.
TEST_P(CodegenFFIExtensionTest, DeclaredArgumentIsNotPromoted)
{
  add_module("pkg",
    "use @ffi_scalar[F32](x: I32, y: F32)\n"
    "primitive Foreign\n"
    "  fun apply(x: F32 = @ffi_scalar(1, 2)) => None\n");

  const char* src =
    "use \"pkg\"\n"
    "use @ffi_scalar[F32](x: I32, ...)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @ffi_scalar(1)\n"
    "    Foreign()";

  TEST_COMPILE(src);

  DO(for_calls("ffi_scalar", 2, [&](LLVMValueRef call)
  {
    EXPECT_EQ(LLVMCountParams(LLVMGetCalledValue(call)), 1u);
    EXPECT_EQ(LLVMTypeOf(LLVMGetOperand(call, 1)), compile->f32);
  }));
}

// The other way around. The C function comes from a declaration that says that
// C takes an F32, and the call's own declaration has `...` there.
TEST_P(CodegenFFIExtensionTest, ArgumentOfAnotherDeclarationIsNotPromoted)
{
  add_module("pkg",
    "use @ffi_scalar[F32](x: I32, ...)\n"
    "primitive Foreign\n"
    "  fun apply(x: F32 = @ffi_scalar(1, F32(2))) => None\n");

  const char* src =
    "use \"pkg\"\n"
    "use @ffi_scalar[F32](x: I32, y: F32)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @ffi_scalar(1, 2)\n"
    "    Foreign()";

  TEST_COMPILE(src);

  unsigned calls = 0;
  DO(for_calls("ffi_scalar", 2, [&](LLVMValueRef call)
  {
    calls++;
    EXPECT_EQ(LLVMCountParams(LLVMGetCalledValue(call)), 2u);
    EXPECT_EQ(LLVMTypeOf(LLVMGetOperand(call, 1)), compile->f32);
  }));
  EXPECT_GE(calls, 2u);
}

// The type of each argument is only known when the method is generated.
TEST_P(CodegenFFIExtensionTest, VariadicArgumentsOfGenericTypesArePromoted)
{
  const char* src =
    "use @ffi_i8[None](count: I32, ...)\n"
    "use @ffi_alias[None](count: I32, ...)\n"
    "use @ffi_field[None](count: I32, ...)\n"
    "type Small is I8\n"
    "class Holder[A: (I8 | U16 | F32)]\n"
    "  let _x: A\n"
    "  new create(x: A) => _x = consume x\n"
    "  fun box call() => @ffi_field(1, _x)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    generic[I8](1)\n"
    "    alias_type(1)\n"
    "    Holder[I8](1).call()\n"
    "  fun generic[A: (I8 | U16 | F32)](x: A) => @ffi_i8(1, x)\n"
    "  fun alias_type(x: Small) => @ffi_alias(1, x)";

  TEST_COMPILE(src);

  for(const char* name : {"ffi_i8", "ffi_alias", "ffi_field"})
  {
    SCOPED_TRACE(name);
    DO(for_calls(name, 2, [&](LLVMValueRef call)
    {
      LLVMValueRef arg = LLVMGetOperand(call, 1);
      ASSERT_NE(LLVMIsASExtInst(arg), nullptr);
      EXPECT_EQ(LLVMTypeOf(arg), compile->i32);
    }));
  }
}

// C returns a U64, so the upper half of the register isn't an extension of the
// I32 that the call takes from it.
TEST_P(CodegenFFIExtensionTest, NarrowerResultThanDeclaredHasNoExtension)
{
  const char* src =
    "use @ffi_wide[U64]()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @ffi_wide[I32]()";

  TEST_COMPILE(src);
  check_extensions("ffi_wide", "-", 1);
}

TEST_P(CodegenFFIExtensionTest, IntrinsicArgumentsAreNotPromoted)
{
  const char* src =
    "use @\"llvm.experimental.stackmap\"[None](id: U64, bytes: U32, ...)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    call(1, 2)\n"
    "  fun call(a: I8, b: F32) =>\n"
    "    @\"llvm.experimental.stackmap\"(0, 0, a, b)";

  TEST_COMPILE(src);

  DO(for_calls("llvm.experimental.stackmap", 4, [&](LLVMValueRef call)
  {
    EXPECT_EQ(LLVMTypeOf(LLVMGetOperand(call, 2)), compile->i8);
    EXPECT_EQ(LLVMTypeOf(LLVMGetOperand(call, 3)), compile->f32);
  }));
}

// C can call a bare function, and Pony can call a C function through a bare
// lambda type.
TEST_P(CodegenFFIExtensionTest, BareFunctionResultsAndFunctionPointerArguments)
{
  const char* src =
    "use @get[@{(I8, Bool, U16, I32): None}]()\n"
    "use @set[None](f: @{(I32): I8}, g: @{(I32): U16}, h: @{(): Bool})\n"
    "primitive P\n"
    "  fun @small_i8(x: I32): I8 => 1\n"
    "  fun @small_u16(x: I32): U16 => 1\n"
    "  fun @small_bool(): Bool => true\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let f = @get()\n"
    "    f(1, true, 2, 3)\n"
    "    @set(P~small_i8(), P~small_u16(), P~small_bool())";

  TEST_COMPILE(src);

  unsigned zeroext = LLVMGetEnumAttributeKindForName("zeroext", 7);
  unsigned signext = LLVMGetEnumAttributeKindForName("signext", 7);

  auto bare_result = [&](const char* name)
  {
    reach_type_t* t = reach_type_name(compile->reach, "P", &opt);
    reach_method_t* m = reach_method(t, TK_AT, stringtab(opt.strtab, name),
      NULL, &opt);
    LLVMValueRef func = ((compile_method_t*)m->c_method)->func;

    return pony_result_extension(func);
  };

  EXPECT_EQ(bare_result("small_i8"), 's');
  EXPECT_EQ(bare_result("small_u16"), 'z');
  EXPECT_EQ(bare_result("small_bool"), 'z');

  // The call through f is the only indirect call with four arguments.
  std::string found;

  for(LLVMValueRef func = LLVMGetFirstFunction(compile->module);
    func != nullptr; func = LLVMGetNextFunction(func))
  {
    for(LLVMBasicBlockRef block = LLVMGetFirstBasicBlock(func);
      block != nullptr; block = LLVMGetNextBasicBlock(block))
    {
      for(LLVMValueRef inst = LLVMGetFirstInstruction(block);
        inst != nullptr; inst = LLVMGetNextInstruction(inst))
      {
        if((LLVMIsACallInst(inst) == nullptr) ||
          (LLVMIsAFunction(LLVMGetCalledValue(inst)) != nullptr) ||
          (LLVMGetNumArgOperands(inst) != 4))
          continue;

        for(unsigned i = 1; i <= 4; i++)
        {
          if(LLVMGetCallSiteEnumAttribute(inst, i, zeroext) != nullptr)
            found += 'z';
          else if(LLVMGetCallSiteEnumAttribute(inst, i, signext) != nullptr)
            found += 's';
          else
            found += '-';
        }
      }
    }
  }

  EXPECT_EQ(found, GetParam().rv64 ? "szzs" : "szz-");
}

// A value pattern can call a bare `eq` with more parameters than the pattern
// has arguments.
TEST_P(CodegenFFIExtensionTest, BareEqOfAValuePattern)
{
  const char* src =
    "primitive P\n"
    "  fun @eq(a: U8, b: I8 = -1, c: Bool = true, d: U16 = 1, e: I32 = 2,\n"
    "    f: U64 = 3): Bool => true\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    match U8(1) | P => None end";

  TEST_COMPILE(src);

  reach_type_t* t = reach_type_name(compile->reach, "P", &opt);
  reach_method_t* m = reach_method(t, TK_AT, stringtab(opt.strtab, "eq"), NULL,
    &opt);
  LLVMValueRef eq = ((compile_method_t*)m->c_method)->func;

  unsigned zeroext = LLVMGetEnumAttributeKindForName("zeroext", 7);
  unsigned signext = LLVMGetEnumAttributeKindForName("signext", 7);

  DO(for_calls(LLVMGetValueName(eq), 6, [&](LLVMValueRef call)
  {
    std::string found;

    for(unsigned i = 1; i <= 6; i++)
    {
      if(LLVMGetCallSiteEnumAttribute(call, i, zeroext) != nullptr)
        found += 'z';
      else if(LLVMGetCallSiteEnumAttribute(call, i, signext) != nullptr)
        found += 's';
      else
        found += '-';
    }

    EXPECT_EQ(found, GetParam().rv64 ? "zszzs-" : "zszz--");
  }));
}

// C can call a method through the address that `addressof` gives. If the
// receiver isn't concrete, any type's method in the slot can be the one.
TEST_P(CodegenFFIExtensionTest, MethodAddressResults)
{
  const char* src =
    "use @call[None](...)\n"
    "trait T\n"
    "  fun slot(): I8\n"
    "trait TagT\n"
    "  fun tag tag_slot(): I8\n"
    "class A is (T & TagT)\n"
    "  fun slot(): I8 => 1\n"
    "  fun taken(): U16 => 1\n"
    "  fun not_taken(): U16 => 1\n"
    "  fun tag tag_taken(): U16 => 1\n"
    "  fun tag tag_slot(): I8 => 1\n"
    "class B is T\n"
    "  fun slot(): I8 => 2\n"
    "class TagB is TagT\n"
    "  fun tag tag_slot(): I8 => 2\n"
    "interface Greater\n"
    "  fun gt(a: U64): Bool\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let a: A ref = A\n"
    "    @call(addressof a.taken)\n"
    "    @call(addressof a.tag_taken)\n"
    "    a.not_taken()\n"
    "    a.tag_slot()\n"
    "    take_tag(a)\n"
    "    take_tag(TagB)\n"
    "    take(a)\n"
    "    take(B)\n"
    "    take_boxed(U64(1))\n"
    "  fun take(t: T) => @call(addressof t.slot)\n"
    "  fun take_tag(t: TagT) => @call(addressof t.tag_slot)\n"
    "  fun take_boxed(g: Greater box) => @call(addressof g.gt)";

  TEST_COMPILE(src);

  auto result = [&](const char* type, const char* name)
  {
    reach_type_t* t = reach_type_name(compile->reach, type, &opt);
    reach_method_t* m = reach_method(t, TK_REF, stringtab(opt.strtab, name),
      NULL, &opt);
    return pony_result_extension(((compile_method_t*)m->c_method)->func);
  };

  EXPECT_EQ(result("A", "taken"), 'z');
  EXPECT_EQ(result("A", "not_taken"), '-');
  EXPECT_EQ(result("A", "tag_taken"), 'z');
  EXPECT_EQ(result("A", "slot"), 's');
  EXPECT_EQ(result("A", "tag_slot"), 's');
  EXPECT_EQ(result("TagB", "tag_slot"), 's');
  EXPECT_EQ(result("B", "slot"), 's');

  // A boxed number's slot has a function that unboxes the receiver.
  reach_type_t* t = reach_type_name(compile->reach, "U64", &opt);
  reach_method_t* m = reach_method(t, TK_BOX, stringtab(opt.strtab, "gt"), NULL,
    &opt);
  ASSERT_NE(m, nullptr);
  LLVMValueRef func = ((compile_method_t*)m->c_method)->func;
  LLVMValueRef unbox = LLVMGetNamedFunction(LLVMGetGlobalParent(func),
    genname_unbox(m->full_name, opt.strtab));
  ASSERT_NE(unbox, nullptr);
  EXPECT_EQ(pony_result_extension(unbox), 'z');
}

// C gets a wrapper with its own convention for a Pony method where the two
// conventions can differ. Of these targets, that's only 64-bit RISC-V. On every
// target, it gets one that returns nothing if the method returns None where its
// address is taken. WA.make returns None too, but its address is taken through
// W, so it has to return the None instance. W.make and M.make have the same
// vtable name.
TEST_P(CodegenFFIExtensionTest, MethodAddressConvention)
{
  const char* src =
    "use @call[None](...)\n"
    "trait T\n"
    "  fun slot(a: F64, b: I8): I8\n"
    "class A is T\n"
    "  fun slot(a: F64, b: I8): I8 => b\n"
    "  fun none() => None\n"
    "  fun float(a: F64): F64 => a\n"
    "  fun small(a: U16): U16 => a\n"
    "  fun wide(a: U128, b: (U64, U128)): U128 => a\n"
    "  fun not_taken(): U8 => 1\n"
    "  fun @bare(a: U64): U64 => a\n"
    "class B is T\n"
    "  fun slot(a: F64, b: I8): I8 => 1\n"
    // The constructor of N shares its vtable name with the method of M.
    "trait M\n"
    "  fun ref make()\n"
    "class MA is M\n"
    "  fun ref make() => None\n"
    "trait W\n"
    "  fun ref make(): Any val\n"
    "class WA is W\n"
    "  fun ref make(): None => None\n"
    "class WB is W\n"
    "  fun ref make(): Any val => U8(1)\n"
    "class N\n"
    "  new make() => None\n"
    "interface Greater\n"
    "  fun gt(a: U64): Bool\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    N.make()\n"
    "    take_make(MA)\n"
    "    take_wide(WA)\n"
    "    take_wide(WB)\n"
    "    take_boxed(U64(1))\n"
    "    @call(addressof this.run)\n"
    "    let a: A ref = A\n"
    "    @call(addressof a.none)\n"
    "    @call(addressof a.float)\n"
    "    @call(addressof a.small)\n"
    "    @call(addressof a.small)\n"
    "    @call(addressof a.wide)\n"
    "    @call(addressof a.bare)\n"
    "    a.not_taken()\n"
    "    take(a)\n"
    "    take(B)\n"
    "  fun take(t: T) => @call(addressof t.slot)\n"
    "  fun take_make(m: M) => @call(addressof m.make)\n"
    "  fun take_wide(w: W) => @call(addressof w.make)\n"
    "  fun take_boxed(g: Greater box) => @call(addressof g.gt)\n"
    "  be run() => None";

  TEST_COMPILE(src);
  bool rv64 = GetParam().rv64;

  auto method = [&](const char* type, const char* name, token_id cap)
  {
    reach_type_t* t = reach_type_name(compile->reach, type, &opt);
    return reach_method(t, cap, stringtab(opt.strtab, name), NULL, &opt);
  };

  unsigned void_wrappers = 0;

  auto check_function = [&](LLVMValueRef func, bool wrapped, char extension,
    bool none)
  {
    ASSERT_NE(func, nullptr);
    LLVMValueRef wrapper = LLVMGetNamedFunction(LLVMGetGlobalParent(func),
      genname_program_fn(LLVMGetValueName(func),
        none ? ".c_void_callback" : ".c_callback", opt.strtab));
    ASSERT_EQ(wrapper != nullptr, wrapped && (rv64 || none));

    if(wrapper == nullptr)
      return;

    EXPECT_NE(LLVMGetFirstUse(wrapper), nullptr);
    EXPECT_EQ(LLVMGetFunctionCallConv(wrapper), (unsigned)LLVMCCallConv);
    EXPECT_EQ(pony_result_extension(wrapper), extension);

    LLVMValueRef call = LLVMGetFirstInstruction(
      LLVMGetEntryBasicBlock(wrapper));
    ASSERT_NE(LLVMIsACallInst(call), nullptr);
    EXPECT_EQ(LLVMGetCalledValue(call), func);
    EXPECT_EQ(LLVMGetInstructionCallConv(call), LLVMGetFunctionCallConv(func));
    EXPECT_TRUE(LLVMIsTailCall(call));
    LLVMValueRef ret = LLVMGetNextInstruction(call);
    ASSERT_NE(LLVMIsAReturnInst(ret), nullptr);
    bool is_void = LLVMGetTypeKind(LLVMTypeOf(call)) == LLVMVoidTypeKind;
    EXPECT_EQ(LLVMGetNumOperands(ret), (is_void || none) ? 0 : 1);
    EXPECT_EQ(LLVMGetTypeKind(LLVMGetReturnType(LLVMGlobalGetValueType(
      wrapper))) == LLVMVoidTypeKind, is_void || none);
    void_wrappers += is_void;
  };

  auto check = [&](const char* type, const char* name, token_id cap,
    bool wrapped, char extension, bool none = false)
  {
    SCOPED_TRACE(std::string(type) + "." + name);
    reach_method_t* m = method(type, name, cap);
    ASSERT_NE(m, nullptr);
    check_function(((compile_method_t*)m->c_method)->func, wrapped, extension,
      none);
  };

  check("A", "none", TK_REF, true, '-', true);
  check("A", "float", TK_REF, true, '-');
  check("A", "small", TK_REF, true, 'z');
  check("A", "wide", TK_REF, true, '-');
  check("A", "not_taken", TK_REF, false, '-');
  check("A", "bare", TK_AT, false, '-');
  check("A", "slot", TK_REF, true, 's');
  check("B", "slot", TK_REF, true, 's');

  check("N", "make", TK_REF, true, '-');
  check("Main", "run", TK_TAG, true, '-', true);
  check("MA", "make", TK_REF, true, '-', true);

  // A boxed number's slot has a function that unboxes the receiver.
  reach_method_t* boxed = method("U64", "gt", TK_BOX);
  ASSERT_NE(boxed, nullptr);
  LLVMValueRef gt = ((compile_method_t*)boxed->c_method)->func;
  check_function(LLVMGetNamedFunction(LLVMGetGlobalParent(gt),
    genname_unbox(boxed->full_name, opt.strtab)), true, 'z', false);

  EXPECT_EQ(void_wrappers, rv64 ? 1u : 0u);

  // The address of a trait's method comes from the slot for C.
  reach_method_t* slot = method("T", "slot", TK_REF);
  ASSERT_NE(slot, nullptr);
  EXPECT_EQ(slot->c_callback_index != UINT32_MAX, rv64);

  for(const char* type : {"M", "W"})
  {
    SCOPED_TRACE(type);
    reach_method_t* make = method(type, "make", TK_REF);
    ASSERT_NE(make, nullptr);
    EXPECT_NE(make->void_callback_index, UINT32_MAX);
    EXPECT_EQ(make->c_callback_index != UINT32_MAX, rv64);
    EXPECT_NE(make->void_callback_index, make->vtable_index);
    EXPECT_NE(make->void_callback_index, make->c_callback_index);
  }

  // The slot that each address comes from.
  auto loaded_index = [&](const char* name, uint32_t expected)
  {
    SCOPED_TRACE(name);
    reach_method_t* m = method("Main", name, TK_REF);
    ASSERT_NE(m, nullptr);
    LLVMValueRef func = ((compile_method_t*)m->c_method)->func;
    LLVMValueRef call = nullptr;

    for(LLVMBasicBlockRef block = LLVMGetFirstBasicBlock(func);
      block != nullptr; block = LLVMGetNextBasicBlock(block))
    {
      for(LLVMValueRef inst = LLVMGetFirstInstruction(block); inst != nullptr;
        inst = LLVMGetNextInstruction(inst))
      {
        if((LLVMIsACallInst(inst) != nullptr) && (LLVMGetCalledValue(inst) ==
          LLVMGetNamedFunction(LLVMGetGlobalParent(func), "call")))
          call = inst;
      }
    }

    ASSERT_NE(call, nullptr);
    LLVMValueRef load = LLVMGetOperand(call, 0);
    ASSERT_NE(LLVMIsALoadInst(load), nullptr);
    LLVMValueRef address = LLVMGetOperand(load, 0);
    ASSERT_NE(LLVMIsAGetElementPtrInst(address), nullptr);
    LLVMValueRef index = LLVMGetOperand(address,
      LLVMGetNumOperands(address) - 1);
    ASSERT_NE(LLVMIsAConstantInt(index), nullptr);
    EXPECT_EQ(LLVMConstIntGetZExtValue(index), expected);
  };

  reach_method_t* w_make = method("W", "make", TK_REF);
  DO(loaded_index("take_make", w_make->void_callback_index));
  DO(loaded_index("take_wide", rv64 ? w_make->c_callback_index :
    w_make->vtable_index));

  reach_method_t* take = method("Main", "take", TK_REF);
  ASSERT_NE(take, nullptr);
  LLVMValueRef take_func = ((compile_method_t*)take->c_method)->func;
  unsigned calls = 0;

  for(LLVMBasicBlockRef block = LLVMGetFirstBasicBlock(take_func);
    block != nullptr; block = LLVMGetNextBasicBlock(block))
  {
    for(LLVMValueRef inst = LLVMGetFirstInstruction(block); inst != nullptr;
      inst = LLVMGetNextInstruction(inst))
    {
      if((LLVMIsACallInst(inst) == nullptr) ||
        (LLVMGetCalledValue(inst) !=
        LLVMGetNamedFunction(LLVMGetGlobalParent(take_func), "call")))
        continue;

      calls++;
      LLVMValueRef load = LLVMGetOperand(inst, 0);
      ASSERT_NE(LLVMIsALoadInst(load), nullptr);
      LLVMValueRef address = LLVMGetOperand(load, 0);
      ASSERT_NE(LLVMIsAGetElementPtrInst(address), nullptr);
      LLVMValueRef index = LLVMGetOperand(address,
        LLVMGetNumOperands(address) - 1);
      ASSERT_NE(LLVMIsAConstantInt(index), nullptr);
      EXPECT_EQ(LLVMConstIntGetZExtValue(index),
        rv64 ? slot->c_callback_index : slot->vtable_index);
    }
  }

  EXPECT_EQ(calls, 1u);
}

TEST_F(CodegenFFITest, CallbackOfMethodWhoseResultIsAUnionOfNone)
{
  // A union whose members are all None is stored as None, so the function
  // pointer has no result.
  for(const char* result : {"None", "(None ref | None val)", "NoneAlias",
    "OrNone[None ref]", "(None | U8)"})
  {
    SCOPED_TRACE(result);
    std::string f = std::string("  fun f(): ") + result;
    std::string src = "use @call[None](...)\n"
      "type NoneAlias is (None ref | None val)\n"
      "type OrNone[X] is (X | None)\n"
      "trait T\n" + f + "\n"
      "class A is T\n" + f + " => None\n"
      "class B is T\n" + f + " => None\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    let a: A ref = A\n"
      "    @call(addressof a.f)\n"
      "    take(a)\n"
      "    take(B)\n"
      "  fun take(t: T) => @call(addressof t.f)";

    TEST_COMPILE(src.c_str());
    bool none = strcmp(result, "(None | U8)") != 0;

    for(const char* type : {"A", "B"})
    {
      SCOPED_TRACE(type);
      reach_type_t* t = reach_type_name(compile->reach, type, &opt);
      ASSERT_NE(t, nullptr);
      reach_method_t* m = reach_method(t, TK_REF, stringtab(opt.strtab, "f"),
        NULL, &opt);
      ASSERT_NE(m, nullptr);
      LLVMValueRef func = ((compile_method_t*)m->c_method)->func;
      LLVMValueRef wrapper = LLVMGetNamedFunction(LLVMGetGlobalParent(func),
        genname_program_fn(LLVMGetValueName(func), ".c_void_callback",
          opt.strtab));
      EXPECT_EQ(wrapper != nullptr, none);
    }

    reach_type_t* t = reach_type_name(compile->reach, "T", &opt);
    ASSERT_NE(t, nullptr);
    reach_method_t* slot = reach_method(t, TK_REF, stringtab(opt.strtab, "f"),
      NULL, &opt);
    ASSERT_NE(slot, nullptr);
    EXPECT_EQ(slot->void_callback_index != UINT32_MAX, none);
  }
}

// A method that returns None is a void function in C. One that returns a union
// with None isn't.
TEST_F(CodegenFFITest, ExportedMethodsThatReturnNone)
{
  std::string dir = testing::TempDir();
  opt.output = dir.c_str();
  opt.bin_name = "ponyc_ffi_none";

  const char* src =
    "type Nothing is None\n"
    "class \\c_api\\ C\n"
    "  new create() => None\n"
    "  fun none(x: U8): None => None\n"
    "  fun alias(): Nothing => None\n"
    "  fun maybe(): (None | U8) => None\n"
    "primitive \\c_api\\ P\n"
    "  fun none(x: None): None => None\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let c = C\n"
    "    c.none(1)\n"
    "    c.alias()\n"
    "    c.maybe()\n"
    "    P.none(None)";

  TEST_COMPILE(src);
  std::remove((dir + "/ponyc_ffi_none_export.h").c_str());
  gen_export_wrappers(compile, program);

  auto check = [&](const char* name, LLVMTypeKind result, unsigned params)
  {
    LLVMValueRef func = LLVMGetNamedFunction(compile->module, name);
    ASSERT_NE(func, nullptr) << name;
    EXPECT_EQ(result, LLVMGetTypeKind(LLVMGetReturnType(
      LLVMGlobalGetValueType(func)))) << name;
    EXPECT_EQ(params, LLVMCountParams(func)) << name;
  };

  DO(check("C_none", LLVMVoidTypeKind, 2));
  DO(check("C_alias", LLVMVoidTypeKind, 1));
  DO(check("C_maybe", LLVMPointerTypeKind, 1));
  DO(check("P_none", LLVMVoidTypeKind, 1));
}

TEST_P(CodegenFFIExtensionTest, ExportedMethodResults)
{
  // The compiler writes a header for the exported type.
  std::string dir = testing::TempDir();
  std::string bin_name = std::string("ponyc_ffi_extension_") +
    GetParam().triple;
  opt.output = dir.c_str();
  opt.bin_name = bin_name.c_str();

  const char* src =
    "primitive \\c_api\\ N\n"
    "  fun i8(x: I32): I8 => -1\n"
    "  fun u16(x: I32): U16 => 1\n"
    "  fun bool(x: I32): Bool => true\n"
    "  fun u32(x: U64): U32 => 1\n"
    "  fun u64(x: U32): U64 => 1\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    N.i8(1)\n"
    "    N.u16(1)\n"
    "    N.bool(1)\n"
    "    N.u32(1)\n"
    "    N.u64(1)";

  TEST_COMPILE(src);
  std::remove((dir + "/" + bin_name + "_export.h").c_str());
  gen_export_wrappers(compile, program);

  auto result = [&](const std::string& name)
  {
    LLVMValueRef func = LLVMGetNamedFunction(compile->module,
      ("N_" + name).c_str());
    EXPECT_NE(func, nullptr) << name;
    return (func != nullptr) ? pony_result_extension(func) : '?';
  };

  EXPECT_EQ(result("i8"), 's');
  EXPECT_EQ(result("u16"), 'z');
  EXPECT_EQ(result("bool"), 'z');
  EXPECT_EQ(result("u32"), GetParam().rv64 ? 's' : '-');
  EXPECT_EQ(result("u64"), '-');
}

TEST_P(CodegenFFIExtensionTest, ConflictingParameterExtensions)
{
  add_module("pkg",
    "use @ffi_scalar[None](x: I16)\n"
    "primitive Foreign\n"
    "  fun apply() => @ffi_scalar(-1)");

  const char* src =
    "use \"pkg\"\n"
    "use @ffi_scalar[None](x: U16)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @ffi_scalar(1)\n"
    "    Foreign()";

  if(GetParam().riscv)
  {
    TEST_ERRORS_1(src,
      "conflicting declarations for FFI function: incompatible RISC-V "
      "integer extensions");
  } else {
    TEST_COMPILE(src);
  }
}

TEST_P(CodegenFFIExtensionTest, ConflictingReturnExtensions)
{
  add_module("pkg",
    "use @ffi_scalar[I16]()\n"
    "primitive Foreign\n"
    "  fun apply(): I16 => @ffi_scalar()");

  const char* src =
    "use \"pkg\"\n"
    "use @ffi_scalar[U16]()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @ffi_scalar()\n"
    "    Foreign()";

  if(GetParam().riscv)
  {
    TEST_ERRORS_1(src,
      "conflicting declarations for FFI function: incompatible RISC-V "
      "integer extensions");
  } else {
    TEST_COMPILE(src);
  }
}

TEST_P(CodegenFFIExtensionTest, CompatibleIntegerExtensions)
{
  add_module("pkg",
    "use @ffi_scalar[I32](x: I32)\n"
    "primitive Foreign\n"
    "  fun apply(): I32 => @ffi_scalar(-1)");

  const char* src =
    "use \"pkg\"\n"
    "use @ffi_scalar[U32](x: U32)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @ffi_scalar(1)\n"
    "    Foreign()";

  TEST_COMPILE(src);
  check_extensions("ffi_scalar", GetParam().rv64 ? "ss" : "--", 1);
}


TEST_F(CodegenFFITest, ReferenceReferenceCompatibility)
{
  const char* pkg =
    "use @foo[None](x: Foo)\n"

    "primitive Foo\n"
    "  fun apply() => @foo(this)";

  const char* src =
    "use \"pkg\"\n"
    "use @foo[None](x: Main)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo(this)\n"
    "    Foo()";

  add_module("pkg", pkg);

  TEST_COMPILE(src);
}


TEST_F(CodegenFFITest, ReferencePointerCompatibility)
{
  const char* pkg =
    "use @foo[None](x: Foo)\n"

    "primitive Foo\n"
    "  fun apply() => @foo(this)";

  const char* src =
    "use \"pkg\"\n"
    "use @foo[None](x: Pointer[Main])\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo(Pointer[Main])\n"
    "    Foo()";

  add_module("pkg", pkg);

  TEST_COMPILE(src);
}


TEST_F(CodegenFFITest, ReferenceUSizeCompatibility)
{
  const char* pkg =
    "use @foo[None](x: Foo)\n"

    "primitive Foo\n"
    "  fun apply() => @foo(this)";

  const char* src =
    "use \"pkg\"\n"
    "use @foo[None](x: USize)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo(0)\n"
    "    Foo()";

  add_module("pkg", pkg);

  TEST_COMPILE(src);
}


TEST_F(CodegenFFITest, PointerPointerCompatibility)
{
  const char* pkg =
    "use @foo[None](x: Pointer[Foo])\n"

    "primitive Foo\n"
    "  fun apply() => @foo(Pointer[Foo])";

  const char* src =
    "use \"pkg\"\n"
    "use @foo[None](x: Pointer[Main])\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo(Pointer[Main])\n"
    "    Foo()";

  add_module("pkg", pkg);

  TEST_COMPILE(src);
}


TEST_F(CodegenFFITest, PointerUSizeCompatibility)
{
  const char* pkg =
    "use @foo[None](x: Pointer[Foo])\n"

    "primitive Foo\n"
    "  fun apply() => @foo(Pointer[Foo])";

  const char* src =
    "use \"pkg\"\n"
    "use @foo[None](x: USize)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo(0)\n"
    "    Foo()";

  add_module("pkg", pkg);

  TEST_COMPILE(src);
}


TEST_F(CodegenFFITest, RuntimeCall)
{
  const char* src =
    "use @pony_ctx[Pointer[None]]()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @pony_ctx()";

  TEST_COMPILE(src);
}



TEST_F(CodegenFFITest, DeclParameterCountConflict)
{
  const char* pkg =
    "use @foo[None](x: U32)\n"

    "primitive Foo\n"
    "  fun apply() => @foo(0)";

  const char* src =
    "use \"pkg\"\n"
    "use @foo[None](x: U32, y: U32)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo(0, 0)\n"
    "    Foo()";

  add_module("pkg", pkg);

  TEST_ERRORS_1(src, "conflicting declarations for FFI function: declarations "
    "have an incompatible number of parameters");
}


// ponyc declares memcmp and puts in every module, before the program does.
TEST_F(CodegenFFITest, RuntimeDeclParameterCountConflict)
{
  const char* too_few =
    "use @memcmp[I32](a: USize, b: USize)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @memcmp(0, 0)";

  TEST_ERRORS_1(too_few, "conflicting declarations for FFI function: "
    "declarations have an incompatible number of parameters");

  const char* too_many =
    "use @puts[I32](s: USize, n: I32)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @puts(0, 0)";

  TEST_ERRORS_1(too_many, "conflicting declarations for FFI function: "
    "declarations have an incompatible number of parameters");
}


TEST_F(CodegenFFITest, RuntimeDeclParameterKindConflict)
{
  const char* number_for_pointer =
    "use @puts[I32](s: F64)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @puts(F64(1))";

  TEST_ERRORS_1(number_for_pointer, "conflicting calls for FFI function: "
    "parameters have incompatible types");
}


TEST_F(CodegenFFITest, CallReturnKindConflict)
{
  const char* src =
    "use @foo[I64]()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo()\n"
    "    @foo[F64]()";

  TEST_ERRORS_1(src, "conflicting calls for FFI function: return values have "
    "incompatible types");
}


TEST_F(CodegenFFITest, DeclParameterTypeConflict)
{
  const char* pkg =
    "use @foo[None](x: U32)\n"

    "primitive Foo\n"
    "  fun apply() => @foo(0)";

  const char* src =
    "use \"pkg\"\n"
    "use @foo[None](x: U64)\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo(0)\n"
    "    Foo()";

  add_module("pkg", pkg);

  TEST_ERRORS_1(src, "conflicting calls for FFI function: parameters "
    "have incompatible types");
}


TEST_F(CodegenFFITest, DeclReturnTypeConflict)
{
  const char* pkg =
    "use @foo[U32]()\n"

    "primitive Foo\n"
    "  fun apply() => @foo()";

  const char* src =
    "use \"pkg\"\n"
    "use @foo[U64]()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo()\n"
    "    Foo()";

  add_module("pkg", pkg);

  TEST_ERRORS_1(src, "conflicting calls for FFI function: return values "
    "have incompatible types");
}

TEST_F(CodegenFFITest, CallReturnTypeConflict)
{
  const char* src =
    "use @foo[U64]()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo()\n"
    "    @foo[U32]()";


  TEST_ERRORS_1(src, "conflicting calls for FFI function: return values "
    "have incompatible types");
}


TEST_F(CodegenFFITest, DeclReturnTypeVoidConflict)
{
  const char* pkg =
    "use @foo[None]()\n"

    "primitive Foo\n"
    "  fun apply() => @foo()";

  const char* src =
    "use \"pkg\"\n"
    "use @foo[Main]()\n"

    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @foo()\n"
    "    Foo()";

  add_module("pkg", pkg);

  TEST_ERRORS_1(src, "conflicting calls for FFI function: return values "
    "have incompatible types");
}


TEST_F(CodegenFFITest, InternalABIFunctionConflict)
{
  const char* src =
    "use @\"Main$Dispatch\"[None]()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @\"Main$Dispatch\"()";

  TEST_ERRORS_1(src, "cannot use 'Main$Dispatch' as an FFI name: name is "
    "already in use by the internal ABI");
}


TEST_F(CodegenFFITest, InternalABIObjectConflict)
{
  const char* src =
    "use @\"Main$Desc\"[None]()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @\"Main$Desc\"()";

  TEST_ERRORS_1(src, "cannot use 'Main$Desc' as an FFI name: name is already "
    "in use by the internal ABI");
}


TEST_F(CodegenFFITest, CFunctionNamedLikeATypeAndAnUnderscore)
{
  const char* src =
    "use @Main_Dispatch[None]()\n"
    "use @Main_Desc[None]()\n"
    "use @Main_tag_create_aoo[None]()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @Main_Dispatch()\n"
    "    @Main_Desc()\n"
    "    @Main_tag_create_aoo()";

  TEST_COMPILE(src);
}


TEST_F(CodegenFFITest, TupleTypeArgumentAfterEllipsis)
{
  // Only code generation knows that the argument is a tuple.
  for(const char* arg : {"P.f[(U32, U32)]((1, 2))", "P.f[Pair]((1, 2))",
    "Q[(U32, U32)]((1, 2)).f()", "P.i[(U32, U32)]((1, 2))"})
  {
    SCOPED_TRACE(arg);
    TearDown();
    SetUp();

    std::string src = std::string("use @foo[None](x: U32, ...)\n"
      "use @\"llvm.donothing\"[None](x: U32, ...)\n"
      "type Pair is (U32, U32)\n"
      "primitive P\n"
      "  fun f[A: Any val](a: A) => @foo(1, a)\n"
      "  fun i[A: Any val](a: A) => @\"llvm.donothing\"(1, a)\n"
      "class Q[A: Any val]\n"
      "  let _a: A\n"
      "  new create(a: A) => _a = a\n"
      "  fun f() => @foo(1, _a)\n"
      "actor Main\n"
      "  new create(env: Env) => ") + arg;

    TEST_ERRORS_1(src.c_str(), "cannot pass tuples as FFI arguments");
  }
}


TEST_F(CodegenFFITest, TupleTypeArgumentForDeclaredParameter)
{
  // The argument is a tuple only after reification.
  for(const char* arg : {
    "P.f[(U32, U32)]((1, 2))",
    "P.f[Pair]((1, 2))",
    "P.r[((String ref, U32) | (String val, U32))]((String, 2))",
    "P.u[(U32, U32), (Any val, U32)]((1, 2))",
    "P.i[(U32, U32)]((1, 2))",
    "P.s[(U32, U32)]((1, 2))",
    "P.c[(U32, U32)]((1, 2), true)",
    "P.v[(U32, U32)]((1, 2))",
    "P.t[U16, (U32, U32)](Array[U16], (1, 2))",
    "P.t2[U16, (U32, U32)](Array[U16], (1, 2))",
    "P.t3[U32, (U32, U32)](Array[U32], (1, 2))",
    "Q[(U32, U32)]((1, 2)).f()"})
  {
    SCOPED_TRACE(arg);
    TearDown();
    SetUp();

    std::string src = std::string("use @foo[None](x: Any val)\n"
      "use @bar[None](x: Any val, ...)\n"
      "use @either[None](x: (Array[U8] box | Any val))\n"
      "use @read[None](x: Any box)\n"
      "use @\"llvm.donothing\"[None](x: Any val)\n"
      "type Pair is (U32, U32)\n"
      "primitive P\n"
      "  fun f[A: Any val](a: A) => @foo(a)\n"
      "  fun u[A: Any val, B: Any val](a: A) =>\n"
      "    let ab: (A | B) = a\n"
      "    @foo(ab)\n"
      "  fun i[A: Any val](a: A) => @\"llvm.donothing\"(a)\n"
      "  fun s[A: Any val](a: A) => @foo((None; a))\n"
      "  fun c[A: Any val](a: A, b: Bool) => @foo(if b then a else a end)\n"
      "  fun v[A: Any val](a: A) => @bar(a, U32(1))\n"
      // The type of both branches together doesn't fit the parameter.
      "  fun t[A: Any #read, B: Any val](a: Array[A] ref, b: B) =>\n"
      "    @either(iftype A <: U8 then a else b end)\n"
      "  fun t2[A: Any #read, B: Any val](a: Array[A] ref, b: B) =>\n"
      "    @either(iftype A <: U32 then \"\" else\n"
      "      iftype A <: U8 then a else b end end)\n"
      "  fun t3[A: Any #read, B: Any val](a: Array[A] ref, b: B) =>\n"
      "    @either(iftype A <: U32 then b else\n"
      "      iftype A <: U8 then a else b end end)\n"
      "  fun r[A: Any #read](a: A) => @read(a)\n"
      "class Q[A: Any val]\n"
      "  let _a: A\n"
      "  new create(a: A) => _a = a\n"
      "  fun f() => @foo(_a)\n"
      "actor Main\n"
      "  new create(env: Env) => ") + arg;

    TEST_ERRORS_1(src.c_str(), "cannot pass tuples as FFI arguments");
  }
}


TEST_F(CodegenFFITest, OpenUnionIsATuple)
{
  static const char* const calls[][2] =
  {
    {"P.any[U32, Any val]((U32(1), 2))", "cannot pass tuples as FFI arguments"},
    {"P.rest[U32, Any val]((U32(1), 2))",
      "cannot pass tuples as FFI arguments"},
    {"P.result[U32, Any val]()", "an FFI function cannot return a tuple"},
    {"C.any((\"\", 2))", "cannot pass tuples as FFI arguments"},
    {"C.rest((\"\", 2))", "cannot pass tuples as FFI arguments"},
    {"P.branch[U16, U32, Any val](Array[U16], (U32(1), 2))",
      "cannot pass tuples as FFI arguments"}
  };

  for(const auto& call : calls)
  {
    std::string src = std::string(
      "use @any[None](x: Any box)\n"
      "use @rest[None](x: U32, ...)\n"
      "use @number[U32]()\n"
      "use @either[None](x: (Array[U8] box | Any val))\n"
      "type U[A: Any val, B: Any val] is ((A, U32) | (B, U32))\n"
      "class C\n"
      "  fun box any(u: ((this->String ref, U32) | (String val, U32))) =>\n"
      "    @any(u)\n"
      "  fun box rest(u: ((this->String ref, U32) | (String val, U32))) =>\n"
      "    @rest(1, u)\n"
      "primitive P\n"
      "  fun any[A: Any val, B: Any val](u: U[A, B]) => @any(u)\n"
      "  fun rest[A: Any val, B: Any val](u: U[A, B]) => @rest(1, u)\n"
      "  fun result[A: Any val, B: Any val]() => @number[U[A, B]]()\n"
      "  fun branch[A: Any #read, B: Any val, D: Any val](a: Array[A] ref,\n"
      "    u: U[B, D]) =>\n"
      "    @either(iftype A <: U8 then a else u end)\n"
      "actor Main\n"
      "  new create(env: Env) => ") + call[0];

    SCOPED_TRACE(call[0]);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), call[1]);
  }
}


TEST_F(CodegenFFITest, OpenUnionIsNotATuple)
{
  // No tuple in the union includes the other, so it's behind a pointer.
  const char* src =
    "use @any[None](x: Any val)\n"
    "use @rest[None](x: U32, ...)\n"
    "use @number[U32]()\n"
    "type U[A: Any val, B: Any val] is ((A, U32) | (B, U32))\n"
    "primitive P\n"
    "  fun any[A: Any val, B: Any val](u: U[A, B]) => @any(u)\n"
    "  fun rest[A: Any val, B: Any val](u: U[A, B]) => @rest(1, u)\n"
    "  fun result[A: Any val, B: Any val]() => @number[U[A, B]]()\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.any[U32, None]((U32(1), 2))\n"
    "    P.rest[U32, None]((U32(1), 2))\n"
    "    P.result[U32, None]()";

  TEST_COMPILE(src);
}


TEST_F(CodegenFFITest, ErrorInUnusedMatchCaseIsReportedOnce)
{
  // The program has a box and a val copy of f, with the same match in each.
  const char* src =
    "use @foo[None](x: Any val)\n"
    "primitive P\n"
    "  fun f[A: Any val](a: A, x: (U8 | None)) =>\n"
    "    match x | let y: U8 => @foo(a) end\n"
    "    None\n"
    "actor Main\n"
    "  new create(env: Env) => P.f[(U32, U32)]((1, 2), None)";

  TEST_ERRORS_1(src, "cannot pass tuples as FFI arguments");
}

TEST_F(CodegenFFITest, ErrorWithAJumpIsReportedOnce)
{
  // The clause is generated for the jump, and again for the normal way out. An
  // error for the jump has to stop the code around it as well.
  for(const char* body : {
    "try if c then return end; x()? then @take(a) end",
    "while c do try if c then break end; x()? then @take(a) end end",
    "while c do try if c then break None end; x()? then @take(a) end end",
    "while c do try if c then continue end; x()? then @take(a) end end",
    // The value of each of these is the result of f, so the part with the jump
    // needs a type, and it has none.
    "try return 1 then @take(a) end",
    "try x()?; 2 else return 1 then @take(a) end",
    "try with d = D do return 1 end then @take(a) end",
    "try with d = D do x()?; 2 end else return 1 then @take(a) end",
    // Here, the error is in the value of the return.
    "try return (@take(a); x()?; 1) else 2 end"})
  {
    SCOPED_TRACE(body);
    std::string src = std::string(
      "use @take[None](...)\n"
      "class D\n"
      "  new ref create() => None\n"
      "  fun ref dispose() => None\n"
      "primitive P\n"
      "  fun x() ? => error\n"
      "  fun f[A: Any val](a: A, c: Bool): (U32 | None) =>\n"
      "    ") + body + "\n"

      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[(U32, U32)]((1, 2), true)";

    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), "cannot pass tuples as FFI arguments");
  }
}


TEST_F(CodegenFFITest, TupleInIftypeBranchErrorIsAtTheValue)
{
  const char* src =
    "use @either[None](x: (Array[U8] box | Any val))\n"
    "primitive P\n"
    "  fun t[A: Any #read, B: Any val](a: Array[A] ref, b: B) =>\n"
    "    @either(iftype A <: U8 then a else\n"
    "      None\n"
    "      b end)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.t[U16, (U32, U32)](Array[U16], (1, 2))";

  TEST_ERRORS_1(src, "cannot pass tuples as FFI arguments");
  DO(check_error_info(0, 6, 7, "argument type is (U32 val, U32 val)", 6, 7));
}


TEST_F(CodegenFFITest, TypeParamForDeclaredParameter)
{
  // Nothing generates the call in g for a tuple, or the branch with the tuple
  // in t. The tuples in w and i have a wider type, and the ones in the unions
  // are behind a pointer. The call in o isn't an FFI call. In c, a branch with
  // a tuple runs, but the type of the branches together fits the parameter.
  const char* src =
    "use @foo[None](x: Any val)\n"
    "use @either[None](x: (Array[U8] box | Any val))\n"
    "class val C\n"
    "primitive P\n"
    "  fun f[A: Any val](a: A) => @foo(a)\n"
    "  fun g[A: Any val](a: A) => iftype A <: U32 then @foo(a) end\n"
    "  fun w[A: Any val](a: A) =>\n"
    "    let b: Any val = a\n"
    "    @foo(b)\n"
    "  fun i[A, B: Any val](a: A, b: B) =>\n"
    "    @foo(iftype A <: Any val then consume a else b end)\n"
    "  fun t[A: Any #read, B: Any val](a: Array[A] ref, b: B) =>\n"
    "    @either(iftype A <: U8 then a else b end)\n"
    "  fun c[A: Any val, B: Any val](a: A) =>\n"
    "    @foo(iftype B <: U8 then \"\" else a end)\n"
    "  fun take(x: (Array[U8] box | Any val)) => None\n"
    "  fun o[A: Any #read, B: Any val](a: Array[A] ref, b: B) =>\n"
    "    take(iftype A <: U8 then a else b end)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U32](1)\n"
    "    P.f[None](None)\n"
    "    P.f[C](C)\n"
    "    P.f[(U32 | None)](1)\n"
    "    P.f[((U32, U32) | None)]((1, 2))\n"
    "    P.g[U32](1)\n"
    "    P.g[(U32, U32)]((1, 2))\n"
    "    P.w[(U32, U32)]((1, 2))\n"
    "    P.i[(U32, U32), U8]((1, 2), 3)\n"
    "    P.t[U8, (U32, U32)](Array[U8], (1, 2))\n"
    "    P.c[(U32, U32), U16]((1, 2))\n"
    "    P.o[U16, (U32, U32)](Array[U16], (1, 2))";

  TEST_COMPILE(src);
}


// The type of the branch with Box[A] is only valid in that branch, so each
// branch is checked. In n, the type of the whole iftype doesn't fit the
// parameter, so each branch is checked too, also in the inner iftype, whose
// type does fit. In wide and nested, the tuple is behind a pointer: it has a
// wider type, or is in the union that the `if` has as its type.
TEST_F(CodegenFFITest, IftypeBranchesForDeclaredParameter)
{
  struct { const char* call; bool tuple; } const rows[] =
  {
    {"P.w[Ti, None](None)", false},
    {"P.w[String, U8](1)", false},
    {"P.w[Ti, (U8, U8)]((1, 2))", false},
    {"P.w[String, (U8, U8)]((1, 2))", true},
    {"P.o[Ti, None, U8](None)", false},
    {"P.o[String, U8, U8](1)", false},
    {"P.o[String, (U8, U8), U8]((1, 2))", false},
    {"P.o[String, (U8, U8), U16]((1, 2))", true},
    {"P.m[Ti, (U8, U8), U8]((1, 2))", true},
    {"P.m[Ti, (U8, U8), U16]((1, 2))", false},
    {"P.n[U8, None, U8](Array[U8], None)", false},
    {"P.n[U16, U8, U16](Array[U16], 1)", false},
    {"P.n[U16, (U8, U8), U8](Array[U16], (1, 2))", false},
    {"P.n[U16, (U8, U8), U16](Array[U16], (1, 2))", true},
    {"P.wide[Ti]()", false},
    {"P.wide[String]()", false},
    {"P.ptr[Ti](0)", false},
    {"P.ptr[String](0)", false},
    {"P.tagged[Ti]()", false},
    {"P.tagged[String]()", false},
    {"P.nested[Ti](true)", false},
    {"P.nested[String](true)", false}
  };

  for(const auto& row : rows)
  {
    std::string src = std::string(
      "use @take[None](x: Any val)\n"
      "use @either[None](x: (Array[U8] box | Any val))\n"
      "use @pointer[None](x: Pointer[None] tag)\n"
      "use @tagged[None](x: Any tag)\n"
      "interface val Small\n"
      "  fun tiny(): U8\n"
      "primitive Ti is Small\n"
      "  fun tiny(): U8 => 0\n"
      "class val Box[A: Small]\n"
      "  new val create() => None\n"
      "primitive P\n"
      "  fun w[A: Any val, B: Any val](b: B) =>\n"
      "    @take(iftype A <: Small then Box[A] else b end)\n"
      "  fun o[A: Any val, B: Any val, D: Any val](b: B) =>\n"
      "    @take(iftype A <: Small then Box[A] elseif D <: U8 then \"\"\n"
      "      else b end)\n"
      "  fun m[A: Any val, B: Any val, D: Any val](b: B) =>\n"
      "    @take(iftype D <: U8 then b elseif A <: Small then Box[A]\n"
      "      else None end)\n"
      "  fun n[A: Any #read, B: Any val, D: Any val](\n"
      "    a: Array[A] ref, b: B) =>\n"
      "    @either(iftype A <: U8 then a else\n"
      "      iftype D <: U8 then \"\" else b end end)\n"
      "  fun wide[A: Any val]() =>\n"
      "    @take(iftype A <: Small then\n"
      "      let v: Any val = (Box[A], U8(1))\n"
      "      v\n"
      "    else\n"
      "      U8(0)\n"
      "    end)\n"
      "  fun ptr[A: Any val](size: USize) =>\n"
      "    @pointer(iftype A <: Small then Pointer[Box[A]] else size end)\n"
      "  fun tagged[A: Any val]() =>\n"
      "    @tagged(iftype A <: Small then Box[A] else \"\" end)\n"
      "  fun nested[A: Any val](c: Bool) =>\n"
      "    @take(iftype A <: Small then Box[A] else\n"
      "      if c then (U8(1), U8(1)) else U8(0) end end)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    ") + row.call + "\n";
    SCOPED_TRACE(row.call);
    TearDown();
    SetUp();

    if(row.tuple)
    {
      TEST_ERRORS_1(src.c_str(), "cannot pass tuples as FFI arguments");
    } else {
      TEST_COMPILE(src.c_str());
    }
  }
}


TEST_F(CodegenFFITest, TypeArgumentMakesUnionATuple)
{
  static const char* const calls[][2] =
  {
    {"P.f[(U32, U32), (U32, U32)]((1, 2))",
      "cannot pass tuples as FFI arguments"},
    {"P.f[(U32, U32), (Any val, U32)]((1, 2))",
      "cannot pass tuples as FFI arguments"},
    {"P.g[(U32, U32), (Any val, U32)]()",
      "an FFI function cannot return a tuple"}
  };

  for(const auto& call : calls)
  {
    std::string src = std::string(
      "use @foo[None](x: U32, ...)\n"
      "primitive P\n"
      "  fun f[A: Any val, B: Any val](a: A) =>\n"
      "    let u: (A | B) = a\n"
      "    @foo(1, u)\n"
      "  fun g[A: Any val, B: Any val](): (A | B) => @foo[(A | B)](1)\n"
      "actor Main\n"
      "  new create(env: Env) =>\n"
      "    P.f[(U32, U32), (U32, None)]((1, 2))\n"
      "    ") + call[0];

    SCOPED_TRACE(call[0]);
    TearDown();
    SetUp();
    TEST_ERRORS_1(src.c_str(), call[1]);
  }
}


TEST_F(CodegenFFITest, TypeParamAfterEllipsis)
{
  // Nothing generates the call in g for a tuple.
  const char* src =
    "use @foo[None](x: U32, ...)\n"
    "primitive P\n"
    "  fun f[A: Any val](a: A) => @foo(1, a)\n"
    "  fun g[A: Any val](a: A) => iftype A <: U32 then @foo(1, a) end\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    P.f[U32](1); P.f[None](None); P.g[U32](1); P.g[(U32, U32)]((1, 2))";

  TEST_COMPILE(src);
}


TEST_F(CodegenFFITest, TupleTypeArgumentAsResult)
{
  const char* src =
    "use @foo[U32](x: U32)\n"
    "primitive P\n"
    "  fun f[A: Any val](): A => @foo[A](1)\n"
    "actor Main\n"
    "  new create(env: Env) => P.f[(U32, U32)]()";

  TEST_ERRORS_1(src, "an FFI function cannot return a tuple");
}


TEST_F(CodegenFFITest, USizeTypeParamToPointerNone)
{
  // Values from @get_u() keep LLVM from folding inttoptr on a constant.
  const char* src =
    "use @get_u[USize]()\n"
    "use @take_direct[None](p: Pointer[None] tag)\n"
    "use @take_isect[None](p: Pointer[None] tag)\n"
    "use @take_first[None](p: Pointer[None] tag)\n"
    "use @take_guard[None](p: Pointer[None] tag)\n"
    "use @take_alias[None](p: Pointer[None] tag)\n"
    "use @take_through[None](p: Pointer[None] tag)\n"
    "use @take_narrowed[None](p: Pointer[None] tag)\n"
    "use @take_branch[None](p: Pointer[None] tag)\n"
    "use @take_field[None](p: Pointer[None] tag)\n"
    "use @take_caps[None](p: Pointer[None] tag)\n"
    "use @take_no_value[None](p: Pointer[None] tag)\n"
    "use @take_forced[None](p: Pointer[None] tag)\n"
    "use @take_forced_branch[None](p: Pointer[None] tag)\n"
    "class Box[A]\n"
    "type Address is USize\n"
    "primitive P\n"
    "  fun direct[A: USize](a: A) => @take_direct(a)\n"
    "  fun isect[A: (Any val & USize)](a: A) => @take_isect(a)\n"
    "  fun first[A: (USize & Any val)](a: A) => @take_first(a)\n"
    "  fun guard[A: Any val](a: A) iftype A <: USize => @take_guard(a)\n"
    "  fun guard[A: Any val](a: A) => None\n"
    "  fun alias[A: Address](a: A) => @take_alias(a)\n"
    "  fun through[A: USize, B: A](b: B) => @take_through(b)\n"
    "  fun narrowed[A: Any #any](a: A) =>\n"
    "    iftype A <: USize then @take_narrowed(a) end\n"
    "  fun caps(a: (USize ref | USize val)) => @take_caps(a)\n"
    "  fun no_value[A: String](a: A) =>\n"
    "    iftype A <: U8 then @take_no_value(a) end\n"
    "  fun forced[A, B: Box[A]](a: A) =>\n"
    "    iftype B <: Box[USize] then @take_forced(a) end\n"
    "  fun forced_branch[A, B: Box[A]](a: A) =>\n"
    "    @take_forced_branch(\n"
    "      iftype B <: Box[USize] then a else Pointer[U8] end)\n"
    "  fun branch[A: Any #any](a: A) =>\n"
    "    @take_branch(iftype A <: USize then a else Pointer[U8] end)\n"
    "class C[A: USize]\n"
    "  let _a: A\n"
    "  new create(a: A) => _a = a\n"
    "  fun f() => @take_field(_a)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let u = @get_u()\n"
    "    P.direct[USize](u)\n"
    "    P.isect[USize](u)\n"
    "    P.first[USize](u)\n"
    "    P.guard[USize](u)\n"
    "    P.guard[String](\"\")\n"
    "    P.alias[USize](u)\n"
    "    P.through[USize, USize](u)\n"
    "    P.narrowed[USize](u)\n"
    "    P.narrowed[String](\"\")\n"
    "    P.caps(u)\n"
    "    P.no_value[String](\"\")\n"
    "    P.forced[USize, Box[USize]](u)\n"
    "    P.forced_branch[USize, Box[USize]](u)\n"
    "    P.branch[USize](u)\n"
    "    C[USize](u).f()";

  TEST_COMPILE(src);

  for(const char* name : {"take_direct", "take_isect", "take_first",
    "take_guard", "take_alias", "take_through", "take_narrowed", "take_branch",
    "take_field", "take_caps", "take_forced", "take_forced_branch"})
  {
    SCOPED_TRACE(name);
    for_calls(name, 1, [&](LLVMValueRef call) {
      LLVMValueRef arg = LLVMGetArgOperand(call, 0);
      ASSERT_NE(LLVMIsAInstruction(arg), nullptr);
      EXPECT_EQ(LLVMGetInstructionOpcode(arg), LLVMIntToPtr);
      EXPECT_EQ(LLVMTypeOf(LLVMGetOperand(arg, 0)), compile->intptr);
    });
  }
}


TEST_F(CodegenFFITest, IftypeUSizeToPointerNoneUsesIntToPtr)
{
  // Values from @get_u() keep LLVM from folding inttoptr on a constant.
  const char* src =
    "use @get_u[USize]()\n"
    "use @take_direct[None](p: Pointer[None] tag)\n"
    "use @take_alias[None](p: VoidPtr)\n"
    "use @take_myusize[None](p: Pointer[None] tag)\n"
    "use @take_viewusize[None](p: Pointer[None] tag)\n"
    "use @take_paren[None](p: Pointer[None] tag)\n"
    "use @take_seq[None](p: Pointer[None] tag)\n"
    "use @take_nested[None](p: Pointer[None] tag)\n"
    "use @take_else_usize[None](p: Pointer[None] tag)\n"
    "use @take_else[None](p: Pointer[None] tag)\n"
    "use @take_any[None](x: Any val)\n"
    "use @take_union[None](x: (USize | None))\n"
    "type VoidPtr is Pointer[None] tag\n"
    "type MyUSize is USize\n"
    "type ViewUSize is box->USize\n"
    "primitive Helper\n"
    "  fun direct[A](u: USize) =>\n"
    "    @take_direct(iftype A <: U8 then u else Pointer[I32] end)\n"
    "  fun via_alias[A](u: USize) =>\n"
    "    @take_alias(iftype A <: U8 then u else Pointer[I32] end)\n"
    "  fun via_myusize[A](u: MyUSize) =>\n"
    "    @take_myusize(iftype A <: U8 then u else Pointer[I32] end)\n"
    "  fun via_viewusize[A](u: ViewUSize) =>\n"
    "    @take_viewusize(iftype A <: U8 then u else Pointer[I32] end)\n"
    "  fun via_paren[A](u: USize) =>\n"
    "    @take_paren((iftype A <: U8 then u else Pointer[I32] end))\n"
    "  fun via_seq[A](u: USize) =>\n"
    "    @take_seq((let t = U8(0); iftype A <: U8 then u\n"
    "      else Pointer[I32] end))\n"
    "  fun nested[A](u: USize) =>\n"
    "    @take_nested(iftype A <: U8 then\n"
    "      iftype A <: U8 then u else Pointer[U16] end\n"
    "      else Pointer[I32] end)\n"
    "  fun else_usize[A](u: USize) =>\n"
    "    @take_else_usize(iftype A <: U8 then Pointer[I32] else u end)\n"
    "  fun else_branch[A](u: USize) =>\n"
    "    @take_else(iftype A <: U8 then u else Pointer[I32] end)\n"
    "  fun boxed_any[A](u: USize) =>\n"
    "    @take_any(iftype A <: U8 then u else None end)\n"
    "  fun boxed_union[A](u: USize) =>\n"
    "    @take_union(iftype A <: U8 then u else None end)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let u = @get_u()\n"
    "    Helper.direct[U8](u)\n"
    "    Helper.via_alias[U8](u)\n"
    "    Helper.via_myusize[U8](u)\n"
    "    Helper.via_viewusize[U8](u)\n"
    "    Helper.via_paren[U8](u)\n"
    "    Helper.via_seq[U8](u)\n"
    "    Helper.nested[U8](u)\n"
    "    Helper.else_usize[I32](u)\n"
    "    Helper.else_branch[I32](u)\n"
    "    Helper.boxed_any[U8](u)\n"
    "    Helper.boxed_union[U8](u)\n";

  TEST_COMPILE(src);

  const char* usize_fns[] =
  {
    "take_direct", "take_alias", "take_myusize", "take_viewusize",
    "take_paren", "take_seq", "take_nested", "take_else_usize"
  };

  for(const char* name : usize_fns)
  {
    SCOPED_TRACE(name);
    for_calls(name, 1, [&](LLVMValueRef call) {
      LLVMValueRef arg = LLVMGetArgOperand(call, 0);
      ASSERT_NE(LLVMIsAInstruction(arg), nullptr);
      EXPECT_EQ(LLVMGetInstructionOpcode(arg), LLVMIntToPtr);
      EXPECT_EQ(LLVMTypeOf(LLVMGetOperand(arg, 0)), compile->intptr);
    });
  }

  const char* non_inttoptr_fns[] =
  {
    "take_else", "take_any", "take_union"
  };

  for(const char* name : non_inttoptr_fns)
  {
    SCOPED_TRACE(name);
    for_calls(name, 1, [&](LLVMValueRef call) {
      LLVMValueRef arg = LLVMGetArgOperand(call, 0);
      EXPECT_EQ(LLVMGetTypeKind(LLVMTypeOf(arg)), LLVMPointerTypeKind);

      if(LLVMIsAInstruction(arg) != nullptr)
        EXPECT_NE(LLVMGetInstructionOpcode(arg), LLVMIntToPtr);
    });
  }
}


TEST_F(CodegenFFITest, IftypeFixedParamBranches)
{
  const char* src =
    "use @take_ptr[None](p: Pointer[None] tag)\n"
    "use @take_cb[None](cb: @{()})\n"
    "use @take_arr[None](a: Array[U8] box)\n"
    "struct S\n"
    "  var x: U8 = 0\n"
    "primitive Helper\n"
    "  fun ptrs[A]() =>\n"
    "    @take_ptr(iftype A <: U8 then Pointer[U8] else Pointer[I32] end)\n"
    "  fun nullable[A]() =>\n"
    "    @take_ptr(iftype A <: U8 then NullablePointer[S].none()\n"
    "      else Pointer[I32] end)\n"
    "  fun bare[A](cb: @{()}) =>\n"
    "    @take_cb(iftype A <: U8 then @{() => None} else cb end)\n"
    "  fun arr[A: Any #read](a: Array[A] ref) =>\n"
    "    @take_arr(iftype A <: U8 then a else Array[U8] end)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    Helper.ptrs[U8]()\n"
    "    Helper.ptrs[I32]()\n"
    "    Helper.nullable[U8]()\n"
    "    Helper.nullable[I32]()\n"
    "    Helper.bare[U8](@{() => None})\n"
    "    Helper.bare[I32](@{() => None})\n"
    "    Helper.arr[U8](Array[U8])\n"
    "    Helper.arr[I32](Array[I32])\n";

  TEST_COMPILE(src);
}


TEST_F(CodegenFFITest, ByValueAndPointerConflictRejected)
{
  add_module("handles",
    "use @file_of[I64](h: Handle \\by_value\\)\n"
    "struct Handle\n"
    "  var file: I64 = 3\n"
    "primitive FileOf\n"
    "  fun apply(h: Handle): I64 => @file_of(h)\n");

  const char* src =
    "use \"handles\"\n"
    "use @file_of[I64](h: Handle)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let h: Handle = Handle\n"
    "    FileOf(h)\n"
    "    @file_of(h)\n";

  const char* errs[] = {
    "conflicting declarations for FFI function: only one of them has "
    "\\by_value\\",
    NULL
  };
  const char* frame0[] = {
    "this call's declaration is here",
    "the declaration with \\by_value\\ is here",
    NULL
  };
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "ir", errs, frames));
  DO(check_error_at(0, 7, 5));
  DO(check_nth_info(0, 0, "this call's declaration is here", 2, 5));
  DO(check_nth_info(0, 1, "the declaration with \\by_value\\ is here", 1, 5));
}


TEST_F(CodegenFFITest, ByValueCrossPackageConflictsRejected)
{
  add_module("geometry",
    "use @count[F64](p: Point \\by_value\\, scale: F64)\n"
    "use @count_with_result[Point \\by_value\\](x: F64)\n"
    "use @size[F64](p: Point \\by_value\\, scale: F32)\n"
    "use @passing[F64](p: Point \\by_value\\, q: Point)\n"
    "use @result[Point](p: Point \\by_value\\)\n"
    "use @result_size[F32](p: Point \\by_value\\)\n"
    "struct Point\n"
    "  var x: F64 = 1\n"
    "  var y: F64 = 2\n"
    "primitive Calls\n"
    "  fun apply(p: Point) =>\n"
    "    @count(p, 1)\n"
    "    @count_with_result(1)\n"
    "    @size(p, 1)\n"
    "    @passing(p, p)\n"
    "    @result(p)\n"
    "    @result_size(p)\n");

  const char* src =
    "use \"geometry\"\n"
    "use @count[F64](p: Point \\by_value\\)\n"
    "use @count_with_result[None](p: Point \\by_value\\, x: F64)\n"
    "use @size[F64](p: Point \\by_value\\, scale: F64)\n"
    "use @passing[F64](p: Point \\by_value\\, q: Point \\by_value\\)\n"
    "use @result[Point \\by_value\\](p: Point \\by_value\\)\n"
    "use @result_size[F64](p: Point \\by_value\\)\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    let p: Point = Point\n"
    "    @count(p)\n"
    "    @count_with_result(p, 1)\n"
    "    @size(p, 1)\n"
    "    @passing(p, p)\n"
    "    @result(p)\n"
    "    @result_size(p)\n"
    "    Calls(p)\n";

  const char* errs[] = {
    "conflicting calls for FFI function: return values have incompatible types",
    "conflicting declarations for FFI function: only one of them has "
    "\\by_value\\ here",
    "conflicting declarations for FFI function: only one of them has "
    "\\by_value\\ here",
    "conflicting calls for FFI function: parameters have incompatible types",
    "conflicting declarations for FFI function: declarations have an "
    "incompatible number of parameters",
    "conflicting declarations for FFI function: declarations have an "
    "incompatible number of parameters",
    NULL
  };
  const char* first_decl[] = {"first declaration is here", NULL};
  const char** frames[] = {
    first_decl, first_decl, first_decl, first_decl, first_decl, first_decl,
    NULL
  };
  DO(test_expected_error_frames(src, "ir", errs, frames));
  DO(check_error_info(0, 6, 5, "first declaration is here", 7, 5));
  DO(check_error_info(1, 5, 13, "first declaration is here", 6, 5));
  DO(check_error_info(2, 4, 40, "first declaration is here", 5, 5));
  DO(check_error_info(3, 3, 5, "first declaration is here", 4, 5));
  DO(check_error_info(4, 2, 5, "first declaration is here", 3, 5));
  DO(check_error_info(5, 1, 5, "first declaration is here", 2, 5));
}


TEST_F(CodegenFFITest, ByValueResultOverrideRejected)
{
  const char* src =
    "use @make[Point \\by_value\\]()\n"
    "struct Point\n"
    "  var x: F64 = 1\n"
    "  var y: F64 = 2\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    @make[None]()\n";

  const char* errs[] = {
    "conflicting calls for FFI function: return values have incompatible types",
    NULL
  };
  const char* frame0[] = {"first declaration is here", NULL};
  const char** frames[] = {frame0, NULL};
  DO(test_expected_error_frames(src, "ir", errs, frames));
  DO(check_error_info(0, 7, 5, "first declaration is here", 1, 5));
}


TEST_F(CodegenFFITest, ConflictingFFIInDefaultMethodOtherDeclaration)
{
  add_module("lib",
    "use @llabs[I64](x: I64)\n"
    "trait T\n"
    "  fun f(): I64 => @llabs(-5)\n");

  const char* src =
    "use l = \"lib\"\n"
    "use @llabs[U8](x: I64)\n"
    "class C is l.T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.f()\n"
    "    @llabs(-7)\n";

  const char* errs[] = {
    "conflicting calls for FFI function: return values have incompatible types",
    NULL
  };
  DO(test_expected_errors(src, "ir", errs));

  // The error is at the call that the compiler generates second, and its frame
  // shows the declaration for the first one. The order comes from a hash table,
  // so either call can be the second.
  if(errors_get_first(opt.check.errors)->line == 7)
  {
    DO(check_error_source(0, 7, "@llabs(-7)"));
    DO(check_frame_at_line(0, 1, "first declaration is here", "@llabs[I64]"));
  }
  else
  {
    DO(check_error_source(0, 3, "@llabs(-5)"));
    DO(check_frame_at_line(0, 2, "first declaration is here", "@llabs[U8]"));
  }

  DO(check_no_frame_contains(0, "inherited by"));
}

TEST_F(CodegenFFITest, ConflictingFFIInObjectLiteralOtherDeclaration)
{
  add_module("lib",
    "use @llabs[I64](x: I64)\n"
    "interface G\n"
    "  fun g(): I64\n"
    "trait T\n"
    "  fun f(): G val =>\n"
    "    object val is G\n"
    "      fun g(): I64 =>\n"
    "        @llabs(-5)\n"
    "    end\n");

  const char* src =
    "use l = \"lib\"\n"
    "use @llabs[U8](x: I64)\n"
    "class C is l.T\n"
    "actor Main\n"
    "  new create(env: Env) =>\n"
    "    C.f().g()\n"
    "    @llabs(-7)\n";

  const char* errs[] = {
    "conflicting calls for FFI function: return values have incompatible types",
    NULL
  };
  DO(test_expected_errors(src, "ir", errs));

  // The error is at the call that the compiler generates second, and its frame
  // shows the declaration for the first one. The order comes from a hash table,
  // so either call can be the second.
  if(errors_get_first(opt.check.errors)->line == 7)
  {
    DO(check_error_source(0, 7, "@llabs(-7)"));
    DO(check_frame_at_line(0, 1, "first declaration is here", "@llabs[I64]"));
  }
  else
  {
    DO(check_error_source(0, 8, "@llabs(-5)"));
    DO(check_frame_at_line(0, 2, "first declaration is here", "@llabs[U8]"));
  }

  DO(check_no_frame_contains(0, "inherited by"));
}
