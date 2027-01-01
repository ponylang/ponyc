"""
# Builtin Tests

This package contains the unit tests for the `builtin` package. These are here
so `builtin` doesn't have to depend on the `PonyTest` package.
"""

use @pony_ctx[Pointer[None]]()
use @pony_alloc[Pointer[U8]](ctx: Pointer[None], size: USize)
use @pony_alloc_final[Pointer[U8]](ctx: Pointer[None], size: USize)
use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
use @pony_triggergc[None](ctx: Pointer[None])
use @ponyint_pagemap_get_chunk[Pointer[None]](p: Pointer[None] tag)

use "pony_test"
use "collections"

actor \nodoc\ Main is TestList
  new create(env: Env) => PonyTest(env, this)
  new make() => None

  fun tag tests(test: PonyTest) =>
    // Tests below function across all systems and are listed alphabetically
    test(_TestAbs)
    test(_TestAddc)
    test(_TestArrayAppend)
    test(_TestArrayChop)
    test(_TestArrayChopOfInterface)
    test(_TestArrayChopWithPush)
    test(_TestArrayCompactMinAlloc)
    test(_TestArrayCreateMinAlloc)
    test(_TestArrayConcat)
    test(_TestArrayConcatIteratorChangesArray)
    test(_TestArrayFind)
    test(_TestArrayFromCPointer)
    test(_TestArrayCopyFrom)
    test(_TestArrayCopyTo)
    test(_TestCopyIntoItself)
    test(_TestArrayCPointerAt)
    test(_TestArrayCopyOverflowBounds)
    test(_TestArrayAppendConcatOverflowBounds)
    test(_TestArrayMultiByteOverflowBounds)
    test(_TestArrayInit)
    test(_TestArrayInsert)
    test(_TestArrayReserveMinAlloc)
    test(_TestArraySlice)
    test(_TestArraySwapElements)
    test(_TestArrayTrim)
    test(_TestArrayTrimInPlace)
    test(_TestArrayTrimInPlaceWithAppend)
    test.property[(U16, U16)](_ArrayUpdateU16Property)
    test.property[(U32, U32)](_ArrayUpdateU32Property)
    test.property[(U64, U64)](_ArrayUpdateU64Property)
    test.property[(U128, U128)](_ArrayUpdateU128Property)
    test(_TestArrayValuesRewind)
    test(_TestArrayKeysRewind)
    test(_TestArrayPairsRewind)
    test(_TestDiv)
    test(_TestDivc)
    test(_TestDivrem)
    test(_TestF32MinMax)
    test(_TestF64MinMax)
    test(_TestFld)
    test(_TestFldc)
    test(_TestFloatToString)
    test(_TestIntToString)
    test(_TestLambdaCapture)
    test(_TestLdexpF32)
    test(_TestMath128)
    test(_TestMod)
    test(_TestModc)
    test(_TestMulc)
    test(_TestNextPow2)
    test(_TestNullablePointer)
    test(_TestNumberConversionSaturation)
    test(_TestRem)
    test(_TestRemc)
    test(_TestRotate)
    test(_TestSignedPartialArithmetic)
    test(_TestSpecialValuesF32)
    test(_TestSpecialValuesF64)
    test(_TestStringAdd)
    test(_TestStringChop)
    test(_TestStringChopWithPush)
    test(_TestStringCompactMinAlloc)
    test(_TestStringCreateMinAlloc)
    test(_TestStringCompare)
    test(_TestStringConcatOffsetLen)
    test(_TestStringAt)
    test(_TestStringDeleteNothing)
    test(_TestStringWithoutRoomForTerminator)
    test(_TestStringReadIntBeforeStart)
    test(_TestStringRFindOffset)
    test(_TestStringContains)
    test(_TestStringCount)
    test(_TestStringCut)
    test(_TestStringFind)
    test(_TestStringFromArray)
    test(_TestStringCPointerAt)
    test(_TestStringFromCPointer)
    test(_TestStringFromIsoArray)
    test(_TestStringIsNullTerminated)
    test(_TestStringJoin)
    test(_TestStringLstrip)
    test(_TestStringReadInt)
    test(_TestStringRecalc)
    test(_TestStringRemove)
    test(_TestStringRepeatStr)
    test(_TestStringReplace)
    test(_TestStringReserveMinAlloc)
    test(_TestStringRFind)
    test(_TestStringRstrip)
    test(_TestStringRunes)
    test(_TestStringSpace)
    test(_TestStringSplit)
    test(_TestStringSplitBy)
    test(_TestStringStrip)
    test(_TestStringStripNonAscii)
    test(_TestStringSubstring)
    test(_TestStringToBool)
    test(_TestStringToFloat)
    test.property(_SubnormalF64RoundtripProperty)
    test.property(_SubnormalF32RoundtripProperty)
    test(_TestStringToI8)
    test(_TestStringToIntLarge)
    test(_TestStringToU8)
    test(_TestStringTrim)
    test(_TestStringTrimInPlace)
    test(_TestStringTrimInPlaceWithAppend)
    test(_TestStringClearWithoutAllocation)
    test(_TestStringMoveBytes)
    test(_TestStringUnshiftZeroWithoutAllocation)
    test(_TestStringTruncate)
    test(_TestStringUTF32)
    test(_TestSubc)
    test(_TestUnsignedPartialArithmetic)
    test(_TestValtrace)

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
     rto.ponynoblock = true

class \nodoc\ iso _TestAbs is UnitTest
  """
  Test abs function
  """
  fun name(): String => "builtin/Int.abs"

  fun apply(h: TestHelper) =>
    h.assert_eq[U8](128, I8(-128).abs())
    h.assert_eq[U8](3, I8(-3).abs())
    h.assert_eq[U8](14, I8(14).abs())
    h.assert_eq[U8](0, I8(0).abs())

    h.assert_eq[U16](128, I16(-128).abs())
    h.assert_eq[U16](32768, I16(-32768).abs())
    h.assert_eq[U16](3, I16(-3).abs())
    h.assert_eq[U16](27, I16(-27).abs())
    h.assert_eq[U16](0, I16(0).abs())

    h.assert_eq[U32](128, I32(-128).abs())
    h.assert_eq[U32](32768, I32(-32768).abs())
    h.assert_eq[U32](2147483648, I32(-2147483648).abs())
    h.assert_eq[U32](3, I32(-3).abs())
    h.assert_eq[U32](124, I32(-124).abs())
    h.assert_eq[U32](0, I32(0).abs())

    h.assert_eq[U64](128, I64(-128).abs())
    h.assert_eq[U64](32768, I64(-32768).abs())
    h.assert_eq[U64](2147483648, I64(-2147483648).abs())
    h.assert_eq[U64](128, I64(-128).abs())
    h.assert_eq[U64](3, I64(-3).abs())
    h.assert_eq[U64](124, I64(-124).abs())
    h.assert_eq[U64](0, I64(0).abs())

    h.assert_eq[U128](128, I128(-128).abs())
    h.assert_eq[U128](32768, I128(-32768).abs())
    h.assert_eq[U128](2147483648, I128(-2147483648).abs())
    h.assert_eq[U128](128, I128(-128).abs())
    h.assert_eq[U128](3, I128(-3).abs())
    h.assert_eq[U128](124, I128(-124).abs())
    h.assert_eq[U128](0, I128(0).abs())

class \nodoc\ iso _TestRotate is UnitTest
  """
  Test rotl and rotr function
  """
  fun name(): String => "builtin/Int.Rotate"

  fun apply(h: TestHelper) =>
    h.assert_eq[U8](0x0F, U8(0x0F).rotl(0))
    h.assert_eq[U8](0x3C, U8(0x0F).rotl(2))
    h.assert_eq[U8](0x0F, U8(0x0F).rotl(8))
    h.assert_eq[U8](0xF0, U8(0x0F).rotl(12))

    h.assert_eq[U8](0x0F, U8(0x0F).rotr(0))
    h.assert_eq[U8](0xC3, U8(0x0F).rotr(2))
    h.assert_eq[U8](0x0F, U8(0x0F).rotr(8))
    h.assert_eq[U8](0xF0, U8(0x0F).rotr(12))

    h.assert_eq[U16](0x00F0, U16(0x00F0).rotl(0))
    h.assert_eq[U16](0x0F00, U16(0x00F0).rotl(4))
    h.assert_eq[U16](0x00F0, U16(0x00F0).rotl(16))
    h.assert_eq[U16](0x0F00, U16(0x00F0).rotl(20))

    h.assert_eq[U16](0x00F0, U16(0x00F0).rotr(0))
    h.assert_eq[U16](0x000F, U16(0x00F0).rotr(4))
    h.assert_eq[U16](0x00F0, U16(0x00F0).rotr(16))
    h.assert_eq[U16](0x000F, U16(0x00F0).rotr(20))

    h.assert_eq[U32](0x0F00, U32(0x0F00).rotl(0))
    h.assert_eq[U32](0xF000, U32(0x0F00).rotl(4))
    h.assert_eq[U32](0x0F00, U32(0x0F00).rotl(32))
    h.assert_eq[U32](0xF000, U32(0x0F00).rotl(36))

    h.assert_eq[U32](0x0F00, U32(0x0F00).rotr(0))
    h.assert_eq[U32](0x00F0, U32(0x0F00).rotr(4))
    h.assert_eq[U32](0x0F00, U32(0x0F00).rotr(32))
    h.assert_eq[U32](0x00F0, U32(0x0F00).rotr(36))

    h.assert_eq[U64](0x0F00, U64(0x0F00).rotl(0))
    h.assert_eq[U64](0xF000, U64(0x0F00).rotl(4))
    h.assert_eq[U64](0x0F00, U64(0x0F00).rotl(64))
    h.assert_eq[U64](0xF000, U64(0x0F00).rotl(68))

    h.assert_eq[U64](0x0F00, U64(0x0F00).rotr(0))
    h.assert_eq[U64](0x00F0, U64(0x0F00).rotr(4))
    h.assert_eq[U64](0x0F00, U64(0x0F00).rotr(64))
    h.assert_eq[U64](0x00F0, U64(0x0F00).rotr(68))

    h.assert_eq[U128](0x0F00, U128(0x0F00).rotl(0))
    h.assert_eq[U128](0xF000, U128(0x0F00).rotl(4))
    h.assert_eq[U128](0x0F00, U128(0x0F00).rotl(128))
    h.assert_eq[U128](0xF000, U128(0x0F00).rotl(132))

    h.assert_eq[U128](0x0F00, U128(0x0F00).rotr(0))
    h.assert_eq[U128](0x00F0, U128(0x0F00).rotr(4))
    h.assert_eq[U128](0x0F00, U128(0x0F00).rotr(128))
    h.assert_eq[U128](0x00F0, U128(0x0F00).rotr(132))

class \nodoc\ iso _TestStringRunes is UnitTest
  """
  Test iterating over the unicode codepoints in a string.
  """
  fun name(): String => "builtin/String.runes"

  fun apply(h: TestHelper) =>
    let result = Array[U32]

    for c in "\u16ddx\ufb04".runes() do
      result.push(c)
    end

    h.assert_array_eq[U32]([0x16dd; 'x'; 0xfb04], result)

class \nodoc\ iso _TestIntToString is UnitTest
  """
  Test converting integers to strings.
  """
  fun name(): String => "builtin/U32.string"

  fun apply(h: TestHelper) =>
    h.assert_eq[String]("0", U32(0).string())
    h.assert_eq[String]("3", U32(3).string())
    h.assert_eq[String]("1234", U32(1234).string())

class \nodoc\ iso _TestFloatToString is UnitTest
  """
  Test converting floats to strings.
  """
  fun name(): String => "builtin/Float.string"

  fun apply(h: TestHelper) =>
    h.assert_eq[String]("0", F32(0).string())
    h.assert_eq[String]("-0.35", F32(-3.5e-1).string())
    h.assert_eq[String]("123.125", F32(123.125).string())
    h.assert_eq[String]("0", F64(0).string())
    h.assert_eq[String]("-0.35", F64(-3.5e-1).string())
    h.assert_eq[String]("123.125", F64(123.125).string())

class \nodoc\ iso _TestStringToBool is UnitTest
  """
  Test converting strings to Bools.
  """
  fun name(): String => "builtin/String.bool"

  fun apply(h: TestHelper) ? =>
    h.assert_eq[Bool](false, "false".bool()?)
    h.assert_eq[Bool](false, "FALSE".bool()?)
    h.assert_eq[Bool](true, "true".bool()?)
    h.assert_eq[Bool](true, "TRUE".bool()?)

    h.assert_error({() ? => "bogus".bool()? })

class \nodoc\ iso _TestStringToFloat is UnitTest
  """
  Test converting strings to floats.
  """
  fun name(): String => "builtin/String.float"

  fun apply(h: TestHelper) ? =>
    h.assert_eq[F32](4.125, "4.125".f32()?)
    h.assert_eq[F64](4.125, "4.125".f64()?)

    h.assert_eq[F32](-4.125e-3, "-4.125e-3".f32()?)
    h.assert_eq[F64](-4.125e-3, "-4.125e-3".f64()?)

    h.assert_eq[F32](1.0, "+1.".f32()?)
    h.assert_eq[F64](1.0, "1.".f64()?)

    // decimal floating-point expression
    h.assert_eq[F64](1.0, "1".f64()?)
    h.assert_eq[F32](1.0, "1".f32()?)
    h.assert_eq[F64](-1234567890.23e2, "-1234567890.23e+2".f64()?)
    h.assert_eq[F32](-1234567890.23e2, "-1234567890.23e+2".f32()?)
    h.assert_eq[F64](-1234567890.23e-2, "-1234567890.23E-2".f64()?)
    h.assert_eq[F32](-1234567890.23e-2, "-1234567890.23E-2".f32()?)
    h.assert_eq[F64](1234567890.23e2, " +1234567890.23e2".f64()?)
    h.assert_eq[F32](1234567890.23e2, " +1234567890.23e2".f32()?)

    // binary floating-point expressions
    h.assert_eq[F64](16.0, "0x10".f64()?)
    h.assert_eq[F32](16.0, "0X10".f32()?)
    h.assert_eq[F64](13.9375, "0XD.F".f64()?)
    h.assert_eq[F32](892.0, "0XD.FP+6".f32()?)
    h.assert_eq[F64](4.015625, "0X10.10p-2".f64()?)

    // not a number
    h.assert_true("NaN".f32()?.nan())
    h.assert_true("+nAn".f64()?.nan())
    h.assert_true(" -nan".f64()?.nan())
    h.assert_true("NaN(123)".f64()?.nan()) // nan-boxing ftw
    h.assert_true("NaN(123)".f32()?.nan()) // nan-boxing ftw

    // infinity
    h.assert_no_error({() ? =>
      h.assert_true("Inf".f64()?.infinite())
    }, "Inf")
    h.assert_no_error({() ? =>
      h.assert_true("\t-infinity".f32()?.infinite())
    }, "\t-infinity")
    h.assert_no_error({() ? =>
      h.assert_true("+INFINITY".f64()?.infinite())
    }, "+INFINITY")

    // subnormal f64 values
    h.assert_eq[F64](5e-324, "5e-324".f64()?)
    h.assert_eq[F64](1e-310, "1e-310".f64()?)
    h.assert_eq[F64](-5e-324, "-5e-324".f64()?)
    h.assert_eq[F64](F64.from_bits(1), F64.from_bits(1).string().f64()?)

    // subnormal f32 values
    h.assert_eq[F32](1e-45, "1e-45".f32()?)
    h.assert_eq[F32](-1e-45, "-1e-45".f32()?)
    h.assert_eq[F32](F32.from_bits(1), F32.from_bits(1).string().f32()?)

    // complete underflow parses to zero
    h.assert_eq[F64](0, "1.18973e-4932".f64()?)
    h.assert_eq[F32](0, "1.18973e-4932".f32()?)

    // Test that non-null terminated strings are well behaved
    //
    // We craft a string that contains 1.1\0, then build a new
    // string that shares the underlying memory, but that only
    // contains the first character.
    //
    // The implementation of f32 / f64 errors if:
    // 1. strtof/strtod set errno and the result is infinite (overflow), or
    // 2. strtof/strtod don't consume the entire string
    //
    // (2) is supposed to cover things like "1.23abc",
    // but it also covers the situations where strtod/strtof
    // walk past the end of our memory allocation.
    //
    // In our example, a buggy version that calls strtof/strtod
    // without checking for a null terminator will raise an error due to (2),
    // since C will happily walk the entire buffer until it reaches
    // \0 at the end of the old allocation for the original string.
    let str = "1.1".trim(0, 1)
    h.assert_no_error({()? => h.assert_eq[F32](1.0, str.f32()? )}, str + " failed for .f32()")
    h.assert_no_error({()? => h.assert_eq[F64](1.0, str.f64()? )}, str + " failed for .f64()")

    // an offset, also in a string without a terminator
    h.assert_eq[F32](2.5, "x2.5".f32(1)?)
    h.assert_eq[F64](2.5, "x2.5".f64(1)?)
    h.assert_eq[F32](2.5, "x2.57".trim(0, 4).f32(1)?)
    h.assert_eq[F64](2.5, "x2.57".trim(0, 4).f64(-3)?)

    let invalid_float_strings: Array[String] = [
      ""
      "1\0"
      "1\x002"
      "a"
      "1.."
      "a.1"
      "~!@#$%^&*()"
      "1.18973e+4932" // overflow
      "1.12232e+4ABC" // trailing characters
      "0x"
      "Infinityi"
      ]
    // The overflow sets errno, and the next call must not see that.
    h.assert_error({() ? => "1e400".f64()? }, "1e400")
    h.assert_true("Inf".f64()?.infinite())
    h.assert_error({() ? => "1e400".f32()? }, "1e400")
    h.assert_true("Inf".f32()?.infinite())

    for invalid_float in invalid_float_strings.values() do
      h.assert_error({() ? => invalid_float.f32()? }, invalid_float + " did not fail for .f32()")
      h.assert_error({() ? => invalid_float.f64()? }, invalid_float + " did not fail for .f64()")
    end

class \nodoc\ iso _TestStringToU8 is UnitTest
  """
  Test converting strings to U8s.
  """
  fun name(): String => "builtin/String.u8"

  fun apply(h: TestHelper) ? =>
    h.assert_eq[U8](0, "0".u8()?)
    h.assert_eq[U8](123, "123".u8()?)
    h.assert_eq[U8](123, "0123".u8()?)
    h.assert_eq[U8](89, "089".u8()?)

    h.assert_error({() ? => "300".u8()? }, "U8 300")
    h.assert_error({() ? => "30L".u8()? }, "U8 30L")
    h.assert_error({() ? => "-10".u8()? }, "U8 -10")

    h.assert_eq[U8](16, "0x10".u8()?)
    h.assert_eq[U8](31, "0x1F".u8()?)
    h.assert_eq[U8](31, "0x1f".u8()?)
    h.assert_eq[U8](31, "0X1F".u8()?)
    h.assert_eq[U8](2, "0b10".u8()?)
    h.assert_eq[U8](2, "0B10".u8()?)
    h.assert_eq[U8](0x8A, "0b1000_1010".u8()?)

    h.assert_error({() ? => "1F".u8()? }, "U8 1F")
    h.assert_error({() ? => "0x".u8()? }, "U8 0x")
    h.assert_error({() ? => "0b3".u8()? }, "U8 0b3")
    h.assert_error({() ? => "0d4".u8()? }, "U8 0d4")

class \nodoc\ iso _TestStringToI8 is UnitTest
  """
  Test converting strings to I8s.
  """
  fun name(): String => "builtin/String.i8"

  fun apply(h: TestHelper) ? =>
    h.assert_eq[I8](0, "0".i8()?)
    h.assert_eq[I8](123, "123".i8()?)
    h.assert_eq[I8](123, "0123".i8()?)
    h.assert_eq[I8](89, "089".i8()?)
    h.assert_eq[I8](-10, "-10".i8()?)

    h.assert_error({() ? => "200".i8()? }, "I8 200")
    h.assert_error({() ? => "30L".i8()? }, "I8 30L")

    h.assert_eq[I8](16, "0x10".i8()?)
    h.assert_eq[I8](31, "0x1F".i8()?)
    h.assert_eq[I8](31, "0x1f".i8()?)
    h.assert_eq[I8](31, "0X1F".i8()?)
    h.assert_eq[I8](2, "0b10".i8()?)
    h.assert_eq[I8](2, "0B10".i8()?)
    h.assert_eq[I8](0x4A, "0b100_1010".i8()?)
    h.assert_eq[I8](-0x4A, "-0b100_1010".i8()?)

    h.assert_error({() ? => "1F".i8()? }, "U8 1F")
    h.assert_error({() ? => "0x".i8()? }, "U8 0x")
    h.assert_error({() ? => "0b3".i8()? }, "U8 0b3")
    h.assert_error({() ? => "0d4".i8()? }, "U8 0d4")

class \nodoc\ iso _TestStringToIntLarge is UnitTest
  """
  Test converting strings to I* and U* types bigger than 8 bit.
  """
  fun name(): String => "builtin/String.toint"

  fun apply(h: TestHelper) ? =>
    h.assert_eq[U16](0, "0".u16()?)
    h.assert_eq[U16](123, "123".u16()?)
    h.assert_error({() ? => "-10".u16()? }, "U16 -10")
    h.assert_error({() ? => "65536".u16()? }, "U16 65536")
    h.assert_error({() ? => "30L".u16()? }, "U16 30L")

    h.assert_eq[I16](0, "0".i16()?)
    h.assert_eq[I16](123, "123".i16()?)
    h.assert_eq[I16](-10, "-10".i16()?)
    h.assert_error({() ? => "65536".i16()? }, "I16 65536")
    h.assert_error({() ? => "30L".i16()? }, "I16 30L")

    h.assert_eq[U32](0, "0".u32()?)
    h.assert_eq[U32](123, "123".u32()?)
    h.assert_error({() ? => "-10".u32()? }, "U32 -10")
    h.assert_error({() ? => "30L".u32()? }, "U32 30L")

    h.assert_eq[I32](0, "0".i32()?)
    h.assert_eq[I32](123, "123".i32()?)
    h.assert_eq[I32](-10, "-10".i32()?)
    h.assert_error({() ? => "30L".i32()? }, "I32 30L")

    h.assert_eq[U64](0, "0".u64()?)
    h.assert_eq[U64](123, "123".u64()?)
    h.assert_error({() ? => "-10".u64()? }, "U64 -10")
    h.assert_error({() ? => "30L".u64()? }, "U64 30L")

    h.assert_eq[I64](0, "0".i64()?)
    h.assert_eq[I64](123, "123".i64()?)
    h.assert_eq[I64](-10, "-10".i64()?)
    h.assert_error({() ? => "30L".i64()? }, "I64 30L")

    h.assert_eq[U128](0, "0".u128()?)
    h.assert_eq[U128](123, "123".u128()?)
    h.assert_error({() ? => "-10".u128()? }, "U128 -10")
    h.assert_error({() ? => "30L".u128()? }, "U128 30L")

    h.assert_eq[I128](0, "0".i128()?)
    h.assert_eq[I128](123, "123".i128()?)
    h.assert_eq[I128](-10, "-10".i128()?)
    h.assert_error({() ? => "30L".i128()? }, "I128 30L")

class \nodoc\ iso _TestStringLstrip is UnitTest
  """
  Test stripping leading characters from a string.
  """
  fun name(): String => "builtin/String.lstrip"

  fun apply(h: TestHelper) =>
    h.assert_eq[String](recover "foobar".clone() .> lstrip("foo") end, "bar")
    h.assert_eq[String](recover "fooooooobar".clone() .> lstrip("foo") end,
      "bar")
    h.assert_eq[String](recover "   foobar".clone() .> lstrip() end, "foobar")
    h.assert_eq[String](recover "  foobar  ".clone() .> lstrip() end,
      "foobar  ")

class \nodoc\ iso _TestStringRstrip is UnitTest
  """
  Test stripping trailing characters from a string.
  """
  fun name(): String => "builtin/String.rstrip"

  fun apply(h: TestHelper) =>
    h.assert_eq[String](recover "foobar".clone() .> rstrip("bar") end, "foo")
    h.assert_eq[String](recover "foobaaaaaar".clone() .> rstrip("bar") end,
      "foo")
    h.assert_eq[String](recover "foobar  ".clone() .> rstrip() end, "foobar")
    h.assert_eq[String](recover "  foobar  ".clone() .> rstrip() end,
      "  foobar")

class \nodoc\ iso _TestStringStrip is UnitTest
  """
  Test stripping leading and trailing characters from a string.
  """
  fun name(): String => "builtin/String.strip"

  fun apply(h: TestHelper) =>
    h.assert_eq[String](recover "  foobar  ".clone() .> strip() end, "foobar")
    h.assert_eq[String](recover "barfoobar".clone() .> strip("bar") end, "foo")
    h.assert_eq[String](recover "foobarfoo".clone() .> strip("foo") end, "bar")
    h.assert_eq[String](recover "foobarfoo".clone() .> strip("bar") end,
      "foobarfoo")

class \nodoc\ iso _TestStringStripNonAscii is UnitTest
  """
  Test stripping leading and trailing characters from a string that
  contains non-ascii text data.
  """
  fun name(): String => "builtin/String.strip_non_ascii"

  fun apply(h: TestHelper) =>
    h.assert_eq[String](recover " 🐎\n".clone() .> strip() end, "🐎")
    h.assert_eq[String](recover "\n🐎\n".clone() .> strip("\n") end, "🐎")
    h.assert_eq[String](recover " 🐎".clone() .> strip("🐎") end, " ")

    h.assert_eq[String](recover " ポニー ".clone() .> strip() end, "ポニー")
    h.assert_eq[String](recover "ポニー ".clone() .> strip(" ") end, "ポニー")

    h.assert_eq[String](recover " źrebię\t".clone() .> strip() end, "źrebię")
    h.assert_eq[String](recover "\tźrebię\t".clone() .> strip("\t") end, "źrebię")

    h.assert_eq[String](recover " პონი\n".clone() .> strip() end, "პონი")
    h.assert_eq[String](recover "\nპონი\n".clone() .> strip("\n") end, "პონი")


class \nodoc\ iso _TestStringRemove is UnitTest
  """
  Test removing characters from a string (independent of leading or trailing).
  """
  fun name(): String => "builtin/String.remove"

  fun apply(h: TestHelper) =>
    let s1 = recover "  foo   bar  ".clone() end
    let s2 = recover "barfoobar".clone() end
    let s3 = recover "f-o-o-b-a-r!".clone() end
    let s4 = recover "f-o-o-b-a-r!".clone() end

    let r1 = s1.remove(" ")
    let r2 = s2.remove("foo")
    let r3 = s3.remove("-")
    let r4 = s4.remove("-!")

    h.assert_eq[USize](r1, 7)
    h.assert_eq[USize](r2, 1)
    h.assert_eq[USize](r3, 5)
    h.assert_eq[USize](r4, 0)

    h.assert_eq[String](consume s1, "foobar")
    h.assert_eq[String](consume s2, "barbar")
    h.assert_eq[String](consume s3, "foobar!")
    h.assert_eq[String](consume s4, "f-o-o-b-a-r!")

class \nodoc\ iso _TestStringSubstring is UnitTest
  """
  Test copying range of characters.
  """
  fun name(): String => "builtin/String.substring"

  fun apply(h: TestHelper) =>
    h.assert_eq[String]("3456", "0123456".substring(3, 99))

    h.assert_eq[String]("345", "0123456".substring(3, 6))
    h.assert_eq[String]("3456", "0123456".substring(3, 7))
    h.assert_eq[String]("3456", "0123456".substring(3))
    h.assert_eq[String]("345", "0123456".substring(3, -1))

class \nodoc\ iso _TestStringCut is UnitTest
  """
  Test cutting part of a string
  """
  fun name(): String => "builtin/String.cut"

  fun apply(h: TestHelper) =>
    h.assert_eq[String]("01236", "0123456".cut(4, 6))
    h.assert_eq[String]("0123", "0123456".cut(4, 7))
    h.assert_eq[String]("0123", "0123456".cut(4))

class \nodoc\ iso _TestStringTrim is UnitTest
  """
  Test trimming part of a string.
  """
  fun name(): String => "builtin/String.trim"

  fun apply(h: TestHelper) =>
    let orig = "0123456"
    h.assert_eq[String]("45", orig.trim(4, 6))
    h.assert_eq[USize](2, orig.trim(4, 6).space())                 // bounded: to - from
    h.assert_eq[String]("456", orig.trim(4, 7))
    h.assert_eq[USize](orig.space() - 4, orig.trim(4, 7).space())  // to-end: orig.space - from
    h.assert_eq[String]("456", orig.trim(4))
    h.assert_eq[USize](orig.space() - 4, orig.trim(4).space())
    h.assert_eq[String]("", orig.trim(4, 4))                       // empty
    h.assert_eq[String]("", orig.trim(4, 1))                       // empty
    h.assert_eq[String]("456", "0123456789".trim(1, 8).trim(3, 6))
    h.assert_eq[USize](3, "0123456789".trim(1, 8).trim(3, 6).space())
    h.assert_eq[String]("456",
      "0123456789".clone().>trim_in_place(1, 8).trim(3, 6))
    h.assert_eq[USize](3,
      "0123456789".clone().>trim_in_place(1, 8).trim(3, 6).space())

    // > 32 bytes: bounded and trim-to-end both derive correctly.
    let big = "0123456789012345678901234567890123456789" // 40 chars
    h.assert_eq[String]("45", big.trim(4, 6))
    h.assert_eq[USize](2, big.trim(4, 6).space())
    h.assert_eq[USize](big.space() - 4, big.trim(4).space())

class \nodoc\ iso _TestStringTrimInPlace is UnitTest
  """
  Test trimming part of a string in place.
  """
  fun name(): String => "builtin/String.trim_in_place"

  fun apply(h: TestHelper) =>
    case(h, "45", "0123456", 4, 6)
    case(h, "456", "0123456", 4, 7)
    case(h, "456", "0123456", 4)
    case(h, "", "0123456", 4, 4)
    case(h, "", "0123456", 4, 1)
    case(h, "456", "0123456789".clone().>trim_in_place(1, 8), 3, 6)
    case(h, "456", "0123456789".trim(1, 8), 3, 6)
    case(h, "", "0123456789".clone().>trim_in_place(1, 8), 3, 3)
    // > 32 bytes
    case(h, "89", "0123456789012345678901234567890123456789", 38, 40)

  fun case(
    h: TestHelper,
    expected: String,
    orig: String,
    from: USize,
    to: USize = -1)
  =>
    let copy: String ref = orig.clone()
    let pre_trim_pagemap = @ponyint_pagemap_get_chunk(copy.cpointer())
    copy.trim_in_place(from, to)
    h.assert_eq[String box](expected, copy)
    h.assert_eq[String box](expected, copy.clone()) // safe to clone
    h.assert_true(copy.space() >= copy.size())
    let post_trim_pagemap = @ponyint_pagemap_get_chunk(copy.cpointer())
    if copy.size() == 0 then
      h.assert_eq[USize](0, post_trim_pagemap.usize())
    else
      h.assert_eq[USize](pre_trim_pagemap.usize(), post_trim_pagemap.usize())
    end

class \nodoc\ iso _TestStringClearWithoutAllocation is UnitTest
  """
  Test that `clear` empties a string that has no allocation, and that the
  string can be appended to afterwards. A string that has an allocation keeps
  its null terminator.
  """
  fun name(): String => "builtin/String.clear_without_allocation"

  fun apply(h: TestHelper) =>
    for s in _StringsWithoutAllocation().values() do
      h.assert_eq[USize](0, s.space())
      s.clear()
      h.assert_eq[String box]("", s)
      s.append("ab")
      h.assert_eq[String box]("ab", s)
    end

    let allocated = String .> append("hello")
    allocated.clear()
    h.assert_eq[String box]("", allocated)
    h.assert_true(allocated.is_null_terminated())

class \nodoc\ iso _TestStringMoveBytes is UnitTest
  """
  shift, unshift, insert_byte and insert_in_place give the right bytes and a
  null terminator, with and without room in the allocation, and with and
  without a terminator before the call.
  """
  fun name(): String => "builtin/String.move_bytes"

  fun apply(h: TestHelper) ? =>
    for size in [as USize: 1; 2; 7; 8; 15; 16; 31; 32; 100].values() do
      let text = recover val
        let t = String
        for i in Range[USize].till(0, size) do t.push('a' + (i % 26).u8()) end
        t
      end
      for make in _makers(text).values() do
        let shifted = make()
        h.assert_eq[U8]('a', shifted.shift()?)
        _check(h, text.substring(1), shifted)

        let unshifted = make()
        unshifted.unshift('Z')
        _check(h, "Z" + text, unshifted)

        for at in Range[USize].till(0, size, (size / 3).max(1)) do
          _insert(h, text, make(), make(), at)
        end
        _insert(h, text, make(), make(), size)
      end
    end

  fun _makers(text: String): Array[{(): String ref} val] =>
    """
    The same text in an allocation with room, in the smallest one that `String`
    makes for it, in one made from an array, and in one where another byte and
    not a terminator follows the text.
    """
    [ as {(): String ref} val:
      {(): String ref => String(text.size() + 64) .> append(text) }
      {(): String ref => String(text.size()) .> append(text) }
      {(): String ref =>
        let bytes: Array[U8] iso = recover Array[U8] .> append(text) end
        String.from_iso_array(consume bytes)
      }
      {(): String ref =>
        let longer: String iso = recover String .> append(text + "!!") end
        (let left: String ref, _) = (consume longer).chop(text.size())
        left
      }
    ]

  fun _insert(
    h: TestHelper,
    text: String,
    byte: String ref,
    string: String ref,
    at: USize)
  =>
    let before: String = text.trim(0, at)
    let after: String = text.trim(at)
    byte.insert_byte(at.isize(), 'Z')
    _check(h, before + "Z" + after, byte)
    string.insert_in_place(at.isize(), "XYZ")
    _check(h, before + "XYZ" + after, string)

  fun _check(h: TestHelper, expected: String, actual: String box) =>
    h.assert_eq[String box](expected, actual)
    h.assert_true(actual.is_null_terminated(), expected + " has no terminator")

class \nodoc\ iso _TestStringUnshiftZeroWithoutAllocation is UnitTest
  """
  Test that `unshift(0)` empties a string that has no allocation, and that
  the string can be appended to afterwards. A string that has an allocation
  keeps its null terminator.
  """
  fun name(): String => "builtin/String.unshift_zero_without_allocation"

  fun apply(h: TestHelper) =>
    for s in _StringsWithoutAllocation().values() do
      h.assert_eq[USize](0, s.space())
      s.unshift(0)
      h.assert_eq[String box]("", s)
      s.append("ab")
      h.assert_eq[String box]("ab", s)
    end

    let allocated = String .> append("hello")
    allocated.unshift(0)
    h.assert_eq[String box]("", allocated)
    h.assert_true(allocated.is_null_terminated())

primitive \nodoc\ _StringsWithoutAllocation
  """
  Empty strings that have no allocation: one trimmed to nothing, the left
  half of a `chop(0)`, and one made from an empty array.
  """
  fun apply(): Array[String ref] =>
    let trimmed = String .> append("hello")
    trimmed.trim_in_place(0, 0)
    (let chopped, _) = (recover iso String .> append("hello") end).chop(0)
    let from_array = String.from_iso_array(recover Array[U8] end)
    [trimmed; consume chopped; consume from_array]

class \nodoc\ iso _TestStringTrimInPlaceWithAppend is UnitTest
  """
  Test trimming part of a string in place then append and trim again

  Verifies we don't get a regression for:
  https://github.com/ponylang/ponyc/issues/1996
  """
  fun name(): String => "builtin/String.trim_in_place_with_append"

  fun apply(h: TestHelper) =>
    let a: String ref = "Hello".clone()
    let big: Array[U8] val = recover val Array[U8].init(U8(1), 12_000) end
    a.trim_in_place(a.size())
    h.assert_eq[String box]("", a)
    a.append(big)
    a.trim_in_place(a.size())
    h.assert_eq[String box]("", a)
    a.append("Hello")
    h.assert_eq[String box]("Hello", a)

class \nodoc\ iso _TestStringIsNullTerminated is UnitTest
  """
  Test checking if a string is null terminated.
  """
  fun name(): String => "builtin/String.is_null_terminated"

  fun apply(h: TestHelper) =>
    h.assert_true("".is_null_terminated())
    h.assert_true("0123456".is_null_terminated())
    h.assert_true("0123456".trim(4, 7).is_null_terminated())
    h.assert_false("0123456".trim(2, 4).is_null_terminated())
    h.assert_true("0123456".trim(2, 4).clone().is_null_terminated())
    h.assert_false("0123456".trim(2, 4).is_null_terminated())

    h.assert_true(
      String.from_iso_array(recover
        ['a'; 'b'; 'c']
      end).is_null_terminated())
    // from_iso_array of an array with no spare capacity is not null-terminated.
    h.assert_false(
      String.from_iso_array(recover
        let a = Array[U8]
        a.reserve(40)
        while a.size() < a.space() do a.push('x') end
        a
      end).is_null_terminated())

class \nodoc\ iso _TestSpecialValuesF32 is UnitTest
  """
  Test whether a F32 is infinite or NaN.
  """
  fun name(): String => "builtin/F32.finite"

  fun apply(h: TestHelper) =>
    // 1
    h.assert_true(F32(1.0).finite())
    h.assert_false(F32(1.0).infinite())
    h.assert_false(F32(1.0).nan())

    // -1
    h.assert_true(F32(-1.0).finite())
    h.assert_false(F32(-1.0).infinite())
    h.assert_false(F32(-1.0).nan())

    // Infinity
    h.assert_false(F32(1.0 / 0.0).finite())
    h.assert_true(F32(1.0 / 0.0).infinite())
    h.assert_false(F32(1.0 / 0.0).nan())

    // - infinity
    h.assert_false(F32(-1.0 / 0.0).finite())
    h.assert_true(F32(-1.0 / 0.0).infinite())
    h.assert_false(F32(-1.0 / 0.0).nan())

    // NaN
    h.assert_false(F32(0.0 / 0.0).finite())
    h.assert_false(F32(0.0 / 0.0).infinite())
    h.assert_true(F32(0.0 / 0.0).nan())

class \nodoc\ iso _TestSpecialValuesF64 is UnitTest
  """
  Test whether a F64 is infinite or NaN.
  """
  fun name(): String => "builtin/F64.finite"

  fun apply(h: TestHelper) =>
    // 1
    h.assert_true(F64(1.0).finite())
    h.assert_false(F64(1.0).infinite())
    h.assert_false(F64(1.0).nan())

    // -1
    h.assert_true(F64(-1.0).finite())
    h.assert_false(F64(-1.0).infinite())
    h.assert_false(F64(-1.0).nan())

    // Infinity
    h.assert_false(F64(1.0 / 0.0).finite())
    h.assert_true(F64(1.0 / 0.0).infinite())
    h.assert_false(F64(1.0 / 0.0).nan())

    // - infinity
    h.assert_false(F64(-1.0 / 0.0).finite())
    h.assert_true(F64(-1.0 / 0.0).infinite())
    h.assert_false(F64(-1.0 / 0.0).nan())

    // NaN
    h.assert_false(F64(0.0 / 0.0).finite())
    h.assert_false(F64(0.0 / 0.0).infinite())
    h.assert_true(F64(0.0 / 0.0).nan())

class \nodoc\ iso _TestF32MinMax is UnitTest
  """
  Test F32.min() and F32.max() IEEE 754-2019 minimum/maximum semantics.
  """
  fun name(): String => "builtin/F32.min_max"

  fun apply(h: TestHelper) =>
    // Normal values
    h.assert_eq[F32](1.0, F32(1.0).min(2.0))
    h.assert_eq[F32](1.0, F32(2.0).min(1.0))
    h.assert_eq[F32](2.0, F32(1.0).max(2.0))
    h.assert_eq[F32](2.0, F32(2.0).max(1.0))

    // Negative values
    h.assert_eq[F32](-2.0, F32(-1.0).min(-2.0))
    h.assert_eq[F32](-1.0, F32(-1.0).max(-2.0))

    // NaN propagation
    let nan = F32(0.0 / 0.0)
    h.assert_true(F32(1.0).min(nan).nan())
    h.assert_true(nan.min(F32(1.0)).nan())
    h.assert_true(F32(1.0).max(nan).nan())
    h.assert_true(nan.max(F32(1.0)).nan())
    h.assert_true(nan.min(nan).nan())
    h.assert_true(nan.max(nan).nan())

    // Equal values
    h.assert_eq[F32](3.0, F32(3.0).min(3.0))
    h.assert_eq[F32](3.0, F32(3.0).max(3.0))

    // Infinity
    let pos_inf = F32(1.0 / 0.0)
    let neg_inf = F32(-1.0 / 0.0)
    h.assert_eq[F32](1.0, F32(1.0).min(pos_inf))
    h.assert_eq[F32](neg_inf, F32(1.0).min(neg_inf))
    h.assert_eq[F32](pos_inf, F32(1.0).max(pos_inf))
    h.assert_eq[F32](1.0, F32(1.0).max(neg_inf))
    h.assert_eq[F32](neg_inf, pos_inf.min(neg_inf))
    h.assert_eq[F32](pos_inf, pos_inf.max(neg_inf))

    // Signed zero: min(-0, +0) = -0, max(-0, +0) = +0
    let neg_zero = F32.from_bits(0x8000_0000)
    let pos_zero = F32(0.0)
    h.assert_eq[U32](0x8000_0000, neg_zero.min(pos_zero).bits())
    h.assert_eq[U32](0x8000_0000, pos_zero.min(neg_zero).bits())
    h.assert_eq[U32](0, neg_zero.max(pos_zero).bits())
    h.assert_eq[U32](0, pos_zero.max(neg_zero).bits())

class \nodoc\ iso _TestF64MinMax is UnitTest
  """
  Test F64.min() and F64.max() IEEE 754-2019 minimum/maximum semantics.
  """
  fun name(): String => "builtin/F64.min_max"

  fun apply(h: TestHelper) =>
    // Normal values
    h.assert_eq[F64](1.0, F64(1.0).min(2.0))
    h.assert_eq[F64](1.0, F64(2.0).min(1.0))
    h.assert_eq[F64](2.0, F64(1.0).max(2.0))
    h.assert_eq[F64](2.0, F64(2.0).max(1.0))

    // Negative values
    h.assert_eq[F64](-2.0, F64(-1.0).min(-2.0))
    h.assert_eq[F64](-1.0, F64(-1.0).max(-2.0))

    // NaN propagation
    let nan = F64(0.0 / 0.0)
    h.assert_true(F64(1.0).min(nan).nan())
    h.assert_true(nan.min(F64(1.0)).nan())
    h.assert_true(F64(1.0).max(nan).nan())
    h.assert_true(nan.max(F64(1.0)).nan())
    h.assert_true(nan.min(nan).nan())
    h.assert_true(nan.max(nan).nan())

    // Equal values
    h.assert_eq[F64](3.0, F64(3.0).min(3.0))
    h.assert_eq[F64](3.0, F64(3.0).max(3.0))

    // Infinity
    let pos_inf = F64(1.0 / 0.0)
    let neg_inf = F64(-1.0 / 0.0)
    h.assert_eq[F64](1.0, F64(1.0).min(pos_inf))
    h.assert_eq[F64](neg_inf, F64(1.0).min(neg_inf))
    h.assert_eq[F64](pos_inf, F64(1.0).max(pos_inf))
    h.assert_eq[F64](1.0, F64(1.0).max(neg_inf))
    h.assert_eq[F64](neg_inf, pos_inf.min(neg_inf))
    h.assert_eq[F64](pos_inf, pos_inf.max(neg_inf))

    // Signed zero: min(-0, +0) = -0, max(-0, +0) = +0
    let neg_zero = F64.from_bits(0x8000_0000_0000_0000)
    let pos_zero = F64(0.0)
    h.assert_eq[U64](0x8000_0000_0000_0000, neg_zero.min(pos_zero).bits())
    h.assert_eq[U64](0x8000_0000_0000_0000, pos_zero.min(neg_zero).bits())
    h.assert_eq[U64](0, neg_zero.max(pos_zero).bits())
    h.assert_eq[U64](0, pos_zero.max(neg_zero).bits())

class \nodoc\ iso _TestLdexpF32 is UnitTest
  """
  Test F32.ldexp, which scales a float by a power of two.
  """
  fun name(): String => "builtin/F32.ldexp"

  fun apply(h: TestHelper) =>
    h.assert_eq[F32](12.0, F32(1.5).ldexp(3))
    h.assert_eq[F32](-3.0, F32(-3.0).ldexp(0))
    h.assert_eq[F32](1.0, F32(4.0).ldexp(-2))

    // every mantissa bit set, so a scale that drops any of them shows up
    let all_ones = F32.from_bits(0x3FFF_FFFF)
    h.assert_eq[U32](0x407F_FFFF, all_ones.ldexp(1).bits())

    // scaling into the subnormal range, and down to the smallest subnormal
    h.assert_eq[U32](0x0040_0000, F32(1.0).ldexp(-127).bits())
    h.assert_eq[U32](0x0000_0001, F32(1.0).ldexp(-149).bits())

    // scaling up from a subnormal
    let smallest = F32.from_bits(0x0000_0001)
    h.assert_eq[U32](0x3F80_0000, smallest.ldexp(149).bits())

    // scaling past the exponent range at either end
    h.assert_eq[U32](0x7F80_0000, F32(1.0).ldexp(200).bits())
    h.assert_eq[U32](0x0000_0000, F32(1.0).ldexp(-200).bits())

    // scaling leaves NaN and the infinities alone
    h.assert_true(F32(0.0 / 0.0).ldexp(3).nan())
    h.assert_eq[U32](0x7F80_0000, F32(1.0 / 0.0).ldexp(-99).bits())
    h.assert_eq[U32](0xFF80_0000, F32(-1.0 / 0.0).ldexp(99).bits())

    // the sign of a zero survives, whether it was scaled or underflowed to
    h.assert_eq[U32](0x8000_0000, F32(-0.0).ldexp(5).bits())
    h.assert_eq[U32](0x8000_0000, F32(-1.0).ldexp(-200).bits())

    // ldexp reverses frexp
    (let mantissa: F32, let exponent: I32) = F32(12.0).frexp()
    h.assert_eq[F32](12.0, mantissa.ldexp(exponent))

class \nodoc\ iso _TestStringReplace is UnitTest
  """
  Test String.replace
  """
  fun name(): String => "builtin/String.replace"

  fun apply(h: TestHelper) =>
    let s = String .> append("this is a robbery, this is a stickup")
    s.replace("is a", "is not a")
    h.assert_eq[String box](s, "this is not a robbery, this is not a stickup")

class \nodoc\ iso _TestStringSplit is UnitTest
  """
  Test String.split
  """
  fun name(): String => "builtin/String.split"

  fun apply(h: TestHelper) ? =>
    var r = "1 2 3  4".split()
    h.assert_eq[USize](r.size(), 5)
    h.assert_eq[String](r(0)?, "1")
    h.assert_eq[String](r(1)?, "2")
    h.assert_eq[String](r(2)?, "3")
    h.assert_eq[String](r(3)?, "")
    h.assert_eq[String](r(4)?, "4")

    r = "1.2,.3,, 4".split(".,")
    h.assert_eq[USize](r.size(), 6)
    h.assert_eq[String](r(0)?, "1")
    h.assert_eq[String](r(1)?, "2")
    h.assert_eq[String](r(2)?, "")
    h.assert_eq[String](r(3)?, "3")
    h.assert_eq[String](r(4)?, "")
    h.assert_eq[String](r(5)?, " 4")

    r = "1 2 3  4".split(where n = 3)
    h.assert_eq[USize](r.size(), 3)
    h.assert_eq[String](r(0)?, "1")
    h.assert_eq[String](r(1)?, "2")
    h.assert_eq[String](r(2)?, "3  4")

    r = "1.2,.3,, 4".split(".,", 4)
    h.assert_eq[USize](r.size(), 4)
    h.assert_eq[String](r(0)?, "1")
    h.assert_eq[String](r(1)?, "2")
    h.assert_eq[String](r(2)?, "")
    h.assert_eq[String](r(3)?, "3,, 4")

class \nodoc\ iso _TestStringSplitBy is UnitTest
  """
  Test String.split_by
  """
  fun name(): String => "builtin/String.split_by"

  fun apply(h: TestHelper) ? =>
    var r = "opinion".split_by("pi")
    h.assert_eq[USize](r.size(), 2)
    h.assert_eq[String](r(0)?, "o")
    h.assert_eq[String](r(1)?, "nion")

    r = "opopgadget".split_by("op")
    h.assert_eq[USize](r.size(), 3)
    h.assert_eq[String](r(0)?, "")
    h.assert_eq[String](r(1)?, "")
    h.assert_eq[String](r(2)?, "gadget")

    r = "simple spaces, with one trailing ".split_by(" ")
    h.assert_eq[USize](r.size(), 6)
    h.assert_eq[String](r(0)?, "simple")
    h.assert_eq[String](r(1)?, "spaces,")
    h.assert_eq[String](r(2)?, "with")
    h.assert_eq[String](r(3)?, "one")
    h.assert_eq[String](r(4)?, "trailing")
    h.assert_eq[String](r(5)?, "")

    r = " with more trailing  ".split_by(" ")
    h.assert_eq[USize](r.size(), 6)
    h.assert_eq[String](r(0)?, "")
    h.assert_eq[String](r(1)?, "with")
    h.assert_eq[String](r(2)?, "more")
    h.assert_eq[String](r(3)?, "trailing")
    h.assert_eq[String](r(4)?, "")
    h.assert_eq[String](r(5)?, "")

    r = "should not split this too much".split(" ", 3)
    h.assert_eq[USize](r.size(), 3)
    h.assert_eq[String](r(0)?, "should")
    h.assert_eq[String](r(1)?, "not")
    h.assert_eq[String](r(2)?, "split this too much")

    let s = "this should not even be split"
    r = s.split_by(" ", 0)
    h.assert_eq[USize](r.size(), 1)
    h.assert_eq[String](r(0)?, s)

    r = s.split_by("")
    h.assert_eq[USize](r.size(), 1)
    h.assert_eq[String](r(0)?, s)

    r = "make some ☃s and ☺ for the winter ☺".split_by("☃")
    h.assert_eq[USize](r.size(), 2)
    h.assert_eq[String](r(0)?, "make some ")
    h.assert_eq[String](r(1)?, "s and ☺ for the winter ☺")

    r = "try with trailing patternpatternpattern".split_by("pattern", 2)
    h.assert_eq[USize](r.size(), 2)
    h.assert_eq[String](r(0)?, "try with trailing ")
    h.assert_eq[String](r(1)?, "patternpattern")

    // Delimiter must not read past _size.
    let v: String val = "abcd".trim(0, 2)
    r = v.split_by("bc")
    h.assert_eq[USize](r.size(), 1)
    h.assert_eq[String](r(0)?, "ab")

class \nodoc\ iso _TestStringAdd is UnitTest
  """
  Test String.add
  """
  fun name(): String => "builtin/String.add"

  fun apply(h: TestHelper) =>
    let empty = String.from_array(recover Array[U8] end)
    h.assert_eq[String]("a" + "b", "ab")
    h.assert_eq[String](empty + "a", "a")
    h.assert_eq[String]("a" + empty, "a")
    h.assert_eq[String](empty + empty, "")
    h.assert_eq[String](empty + "", "")
    h.assert_eq[String]("" + empty, "")
    h.assert_eq[String]("a" + "abc".trim(1, 2), "ab")
    h.assert_eq[String]("" + "abc".trim(1, 2), "b")
    h.assert_eq[String]("a" + "".trim(1, 1), "a")

class \nodoc\ iso _TestStringJoin is UnitTest
  """
  Test String.join
  """
  fun name(): String => "builtin/String.join"

  fun apply(h: TestHelper) =>
    h.assert_eq[String]("_".join(["zomg"].values()), "zomg")
    h.assert_eq[String]("_".join(["hi"; "there"].values()), "hi_there")
    h.assert_eq[String](" ".join(["1"; ""; "2"; ""].values()), "1  2 ")
    h.assert_eq[String](" ".join([U32(1); U32(4)].values()), "1 4")
    h.assert_eq[String](" ".join(Array[String].values()), "")

class \nodoc\ iso _TestStringCount is UnitTest
  """
  Test String.count
  """
  fun name(): String => "builtin/String.count"

  fun apply(h: TestHelper) =>
    let testString: String = "testString"
    h.assert_eq[USize](testString.count(testString), 1)
    h.assert_eq[USize](testString.count("testString"), 1)
    h.assert_eq[USize]("testString".count(testString), 1)
    h.assert_eq[USize]("".count("zomg"), 0)
    h.assert_eq[USize]("zomg".count(""), 0)
    h.assert_eq[USize]("azomg".count("zomg"), 1)
    h.assert_eq[USize]("zomga".count("zomg"), 1)
    h.assert_eq[USize]("atatat".count("at"), 3)
    h.assert_eq[USize]("atatbat".count("at"), 3)
    h.assert_eq[USize]("atata".count("ata"), 1)
    h.assert_eq[USize]("tttt".count("tt"), 2)
    h.assert_eq[USize]("".count(""), 0)

    // The offset applies even when the strings are equal.
    h.assert_eq[USize]("abc".count("abc", 0), 1)
    h.assert_eq[USize]("abc".count("abc", 1), 0)
    h.assert_eq[USize]("abc".count("abc", 3), 0)
    h.assert_eq[USize]("abc".count("abc", -2), 0)
    h.assert_eq[USize]("abc".count("abc", -3), 1)
    h.assert_eq[USize]("abc".count("abc", -4), 0)
    h.assert_eq[USize]("abcabc".count("abc", 1), 1)

    // Needle must not read past _size.
    let v: String val = "abcd".trim(0, 2)
    h.assert_eq[USize](v.count("ab"), 1)
    h.assert_eq[USize](v.count("bc"), 0)
    h.assert_eq[USize](v.count("abcd"), 0)

class \nodoc\ iso _TestStringCompare is UnitTest
  """
  Test comparing strings.
  """
  fun name(): String => "builtin/String.compare"

  fun apply(h: TestHelper) =>
    h.assert_eq[Compare](Equal, "foo".compare("foo"))
    h.assert_eq[Compare](Greater, "foo".compare("bar"))
    h.assert_eq[Compare](Less, "bar".compare("foo"))

    h.assert_eq[Compare](Less, "abc".compare("bc"))

    h.assert_eq[Compare](Equal, "foo".compare_sub("foo", 3))
    h.assert_eq[Compare](Greater, "foo".compare_sub("bar", 3))
    h.assert_eq[Compare](Less, "bar".compare_sub("foo", 3))

    h.assert_eq[Compare](Equal, "foobar".compare_sub("foo", 3))
    h.assert_eq[Compare](Greater, "foobar".compare_sub("foo", 4))

    h.assert_eq[Compare](Less, "foobar".compare_sub("oob", 3, 0))
    h.assert_eq[Compare](Equal, "foobar".compare_sub("oob", 3, 1))

    h.assert_eq[Compare](
      Equal, "ab".compare_sub("ab", 2 where ignore_case = false))
    h.assert_eq[Compare](
      Greater, "ab".compare_sub("Ab", 2 where ignore_case = false))
    h.assert_eq[Compare](
      Greater, "ab".compare_sub("aB", 2 where ignore_case = false))
    h.assert_eq[Compare](
      Greater, "ab".compare_sub("AB", 2 where ignore_case = false))
    h.assert_eq[Compare](
      Less, "AB".compare_sub("ab", 2 where ignore_case = false))
    h.assert_eq[Compare](
      Equal, "AB".compare_sub("AB", 2 where ignore_case = false))

    h.assert_eq[Compare](
      Equal, "ab".compare_sub("ab", 2 where ignore_case = true))
    h.assert_eq[Compare](
      Equal, "ab".compare_sub("Ab", 2 where ignore_case = true))
    h.assert_eq[Compare](
      Equal, "ab".compare_sub("aB", 2 where ignore_case = true))
    h.assert_eq[Compare](
      Equal, "ab".compare_sub("AB", 2 where ignore_case = true))
    h.assert_eq[Compare](
      Equal, "AB".compare_sub("ab", 2 where ignore_case = true))
    h.assert_eq[Compare](
      Equal, "AB".compare_sub("AB", 2 where ignore_case = true))

    // With `ignore_case`, letters are ordered by their lower case.
    h.assert_eq[Compare](Equal, "foo".compare_sub("bar", 2, -4, -4))
    for (a, b, order) in
      [ ("a", "B", Less); ("B", "a", Greater); ("A", "b", Less)
        ("b", "A", Greater); ("aB", "Aa", Greater); ("Z", "_", Greater)
        ("_", "z", Less); ("@", "`", Less); ("[", "{", Less)
        ("a", "", Greater); ("", "A", Less) ].values()
    do
      h.assert_eq[Compare](
        order, a.compare_sub(b, 2 where ignore_case = true), a + " " + b)
    end

    h.assert_eq[Compare](Equal, "foobar".compare_sub("bar", 2, -2, -2))

    // An offset at the end or past it leaves nothing to compare.
    for offset in [as ISize: 3; 4; 100].values() do
      h.assert_eq[Compare](Equal, "foo".compare_sub("bar", 2, offset, offset))
      h.assert_eq[Compare](Less, "foo".compare_sub("bar", 2, offset, 0))
      h.assert_eq[Compare](Greater, "foo".compare_sub("bar", 2, 0, offset))
    end

    h.assert_eq[Compare](Greater, "one".compare("four"),
      "\"one\" > \"four\"")
    h.assert_eq[Compare](Less, "four".compare("one"),
      "\"four\" < \"one\"")
    h.assert_eq[Compare](Equal, "one".compare("one"),
      "\"one\" == \"one\"")
    h.assert_eq[Compare](Less, "abc".compare("abcd"),
      "\"abc\" < \"abcd\"")
    h.assert_eq[Compare](Greater, "abcd".compare("abc"),
      "\"abcd\" > \"abc\"")
    h.assert_eq[Compare](Equal, "abcd".compare_sub("abc", 3),
      "\"abcx\" == \"abc\"")
    h.assert_eq[Compare](Equal, "abc".compare_sub("abcd", 3),
      "\"abc\" == \"abcx\"")
    h.assert_eq[Compare](Equal, "abc".compare_sub("abc", 4),
      "\"abc\" == \"abc\"")
    h.assert_eq[Compare](Equal, "abc".compare_sub("babc", 4, 1, 2),
      "\"xbc\" == \"xxbc\"")

class \nodoc\ iso _TestStringAt is UnitTest
  """
  Test String.at
  """
  fun name(): String => "builtin/String.at"

  fun apply(h: TestHelper) =>
    h.assert_true("testString".at("test"))
    h.assert_true("testString".at("String", 4))
    h.assert_true("testString".at("String", -6))
    h.assert_true("testString".at("", 10))
    h.assert_false("testString".at("String", 5))
    h.assert_false("testString".at("testStrings"))
    h.assert_false("".at("t"))

    // "cde", with a "b" in front of it and an "f" behind it.
    let view: String val = "abcdef".trim(2, 5)
    h.assert_false(view.at("bcde", -4))
    h.assert_false(view.at("abcd", -5))
    h.assert_false(view.at("cdef"))
    h.assert_false(view.at("ef", -1))
    h.assert_false(view.at("", -4))
    h.assert_false(view.at("cde", ISize.min_value()))
    h.assert_false(view.at("cde", ISize.max_value()))

    // Each view of a string with repeated parts, at each offset around it.
    let whole: String val = "abaab"
    let views = Array[String]
    for from in Range[USize].till(0, whole.size() + 1) do
      for to in Range[USize].till(from, whole.size() + 1) do
        views.push(whole.trim(from, to))
      end
    end

    for string in views.values() do
      for part in views.values() do
        for offset in Range[ISize].till(-8, 9) do
          let start =
            if offset < 0 then string.size().isize() + offset else offset end
          let expected =
            (start >= 0) and
            ((start.usize() + part.size()) <= string.size()) and
            (string.substring(start, start + part.size().isize()) == part)
          h.assert_eq[Bool](
            expected,
            string.at(part, offset),
            "\"" + string + "\".at(\"" + part + "\", " + offset.string() + ")")
        end
      end
    end

class \nodoc\ iso _TestStringDeleteNothing is UnitTest
  """
  Deleting no bytes changes neither the string nor the one after it in memory.
  """
  fun name(): String => "builtin/String.delete.nothing"

  fun apply(h: TestHelper) =>
    for offset in Range[ISize].till(-6, 7) do
      let both: String iso = recover String .> append("leftRIGHT") end
      (let left: String ref, let right: String val) = (consume both).chop(4)
      left.delete(offset, 0)
      h.assert_eq[String]("left", left.clone(), offset.string())
      h.assert_eq[String]("RIGHT", right, offset.string())
    end

class \nodoc\ iso _TestStringWithoutRoomForTerminator is UnitTest
  """
  String.shift and String.push_utf32 work on the left half of a chopped string,
  which has no room for a terminator, and leave the right half as it is.
  """
  fun name(): String => "builtin/String.chop.shift_and_push"

  fun apply(h: TestHelper) ? =>
    let both: String iso = recover String .> append("leftRIGHT") end
    (let left: String ref, let right: String val) = (consume both).chop(4)
    h.assert_eq[U8]('l', left.shift()?)
    h.assert_eq[String]("eft", left.clone())
    h.assert_true(left.is_null_terminated())
    h.assert_eq[String]("RIGHT", right)

    for value in [as U32: 'x'; 0xE9; 0x20AC; 0x1F600].values() do
      let text: String iso = recover String .> append("leftRIGHT") end
      (let start: String ref, let rest: String val) = (consume text).chop(4)
      start.push_utf32(value)
      h.assert_eq[String]("left" + String.from_utf32(value), start.clone())
      h.assert_true(start.is_null_terminated())
      h.assert_eq[String]("RIGHT", rest)
    end

class \nodoc\ iso _TestStringReadIntBeforeStart is UnitTest
  """
  String.read_int finds nothing at an offset before the start, although the
  bytes in front of the string look like the prefix of a number.
  """
  fun name(): String => "builtin/String.read_int.before_start"

  fun apply(h: TestHelper) ? =>
    for whole in ["0x12345"; "0b10101"].values() do
      let digits = whole.trim(2)
      for offset in Range[ISize].till(-10, -5) do
        (let value, let used) = digits.read_int[U32](offset)?
        h.assert_eq[U32](0, value, offset.string())
        h.assert_eq[USize](0, used, offset.string())
      end
    end

    // The last characters are too few for a prefix and a digit.
    (let value, let used) = "10x".read_int[U32](-2)?
    h.assert_eq[U32](0, value)
    h.assert_eq[USize](1, used)

class \nodoc\ iso _TestStringRFindOffset is UnitTest
  """
  String.rfind searches up to and including the byte at the offset.
  """
  fun name(): String => "builtin/String.rfind.offset"

  fun apply(h: TestHelper) ? =>
    h.assert_eq[ISize](3, "abcabc".rfind("abc", ISize.max_value())?)
    h.assert_eq[ISize](0, "abcabc".rfind("abc", 4)?)
    h.assert_eq[ISize](0, "abcabc".rfind("abc", 5, 1)?)
    h.assert_error({() ? => "abcabc".rfind("abc", 4, 1)? })
    h.assert_error({() ? => "abcabc".rfind("abc", ISize.min_value())? })
    h.assert_error({() ? => "abcabc".rfind("", 2)? })
    h.assert_error({() ? => "abcabc".rfind("", -9)? })

    let string: String val = "abaab"
    for from in Range[USize].till(0, string.size()) do
      for to in Range[USize].through(from + 1, string.size()) do
        let part = string.trim(from, to)
        for offset in Range[ISize].till(-8, 9) do
          let last =
            if offset < 0 then string.size().isize() + offset else offset end
          var expected: (ISize | None) = None
          for start in Range[USize].till(0, string.size()) do
            let stop = start + part.size()
            if (stop <= string.size()) and (stop.isize() <= (last + 1)) and
              (string.substring(start.isize(), stop.isize()) == part)
            then
              expected = start.isize()
            end
          end
          let actual = try string.rfind(part, offset)? else None end
          h.assert_eq[String](
            _text(expected), _text(actual), part + " " + offset.string())
        end
      end
    end

  fun _text(index: (ISize | None)): String =>
    match index
    | let i: ISize => i.string()
    | None => "none"
    end

class \nodoc\ iso _TestStringContains is UnitTest
  fun name(): String => "builtin/String.contains"

  fun apply(h: TestHelper) =>
    let s = "hello there"

    h.assert_eq[Bool](s.contains("h"), true)
    h.assert_eq[Bool](s.contains("e"), true)
    h.assert_eq[Bool](s.contains("l"), true)
    h.assert_eq[Bool](s.contains("l"), true)
    h.assert_eq[Bool](s.contains("o"), true)
    h.assert_eq[Bool](s.contains(" "), true)
    h.assert_eq[Bool](s.contains("t"), true)
    h.assert_eq[Bool](s.contains("h"), true)
    h.assert_eq[Bool](s.contains("e"), true)
    h.assert_eq[Bool](s.contains("r"), true)
    h.assert_eq[Bool](s.contains("e"), true)

    h.assert_eq[Bool](s.contains("hel"), true)
    h.assert_eq[Bool](s.contains("o th"), true)
    h.assert_eq[Bool](s.contains("er"), true)

    h.assert_eq[Bool](s.contains("a"), false)
    h.assert_eq[Bool](s.contains("b"), false)
    h.assert_eq[Bool](s.contains("c"), false)
    h.assert_eq[Bool](s.contains("d"), false)
    h.assert_eq[Bool](s.contains("!"), false)
    h.assert_eq[Bool](s.contains("?"), false)

    h.assert_eq[Bool](s.contains("h th"), false)
    h.assert_eq[Bool](s.contains("ere "), false)
    h.assert_eq[Bool](s.contains(" hello"), false)
    h.assert_eq[Bool](s.contains("?!"), false)

    // Needle must not read past _size.
    let v: String val = "abcd".trim(0, 2) // "ab" backed by "abcd"
    h.assert_eq[Bool](v.contains("ab"), true)
    h.assert_eq[Bool](v.contains("b"), true)
    h.assert_eq[Bool](v.contains("bc"), false)
    h.assert_eq[Bool](v.contains("cd"), false)
    h.assert_eq[Bool](v.contains("abcd"), false)
    h.assert_eq[Bool](v.contains("abc"), false)

    // Needle at the exact end boundary.
    h.assert_eq[Bool]("abc".contains("c"), true)
    h.assert_eq[Bool]("abc".contains("bc"), true)
    h.assert_eq[Bool]("abc".contains("abc"), true)
    h.assert_eq[Bool]("abc".contains("abcd"), false)

    // Needle longer than the string.
    h.assert_eq[Bool]("a".contains("ab"), false)
    h.assert_eq[Bool]("".contains("a"), false)

    // Out-of-range negative offset must not overflow the loop guard.
    h.assert_eq[Bool]("".contains("x", -1), false)
    h.assert_eq[Bool]("a".contains("xy", -2), false)

class \nodoc\ iso _TestStringReadInt is UnitTest
  """
  Test converting string at given index to integer.
  """
  fun name(): String => "builtin/String.read_int"

  fun apply(h: TestHelper) ? =>
    // 8-bit
    let u8_lo = "...0...".read_int[U8](3, 10)?
    let u8_hi = "...255...".read_int[U8](3, 10)?
    let i8_lo = "...-128...".read_int[I8](3, 10)?
    let i8_hi = "...127...".read_int[I8](3, 10)?

    h.assert_true((u8_lo._1 == 0) and (u8_lo._2 == 1))
    h.assert_true((u8_hi._1 == 255) and (u8_hi._2 == 3))
    h.assert_true((i8_lo._1 == -128) and (i8_lo._2 == 4))
    h.assert_true((i8_hi._1 == 127) and (i8_hi._2 == 3))

    // 32-bit
    let u32_lo = "...0...".read_int[U32](3, 10)?
    let u32_hi = "...4_294_967_295...".read_int[U32](3, 10)?
    let i32_lo = "...-2147483648...".read_int[I32](3, 10)?
    let i32_hi = "...2147483647...".read_int[I32](3, 10)?

    h.assert_true((u32_lo._1 == 0) and (u32_lo._2 == 1))
    h.assert_true((u32_hi._1 == 4_294_967_295) and (u32_hi._2 == 13))
    h.assert_true((i32_lo._1 == -2147483648) and (i32_lo._2 == 11))
    h.assert_true((i32_hi._1 == 2147483647) and (i32_hi._2 == 10))

    // hexadecimal
    let hexa = "...DEADBEEF...".read_int[U32](3, 16)?
    h.assert_true((hexa._1 == 0xDEADBEEF) and (hexa._2 == 8))

    // octal
    let oct = "...777...".read_int[U16](3, 8)?
    h.assert_true((oct._1 == 511) and (oct._2 == 3))

    // misc
    var u8_misc = "...000...".read_int[U8](3, 10)?
    h.assert_true((u8_misc._1 == 0) and (u8_misc._2 == 3))

    u8_misc = "...-123...".read_int[U8](3, 10)?
    h.assert_true((u8_misc._1 == 0) and (u8_misc._2 == 0))

    u8_misc = "...-0...".read_int[U8](3, 10)?
    h.assert_true((u8_misc._1 == 0) and (u8_misc._2 == 0))

class \nodoc\ iso _TestStringUTF32 is UnitTest
  """
  Test the UTF32 encoding and decoding
  """
  fun name(): String => "builtin/String.utf32"

  fun apply(h: TestHelper) ? =>
    var s = String.from_utf32(' ')
    h.assert_eq[USize](1, s.size())
    h.assert_eq[U8](' ', s(0)?)
    h.assert_eq[U32](' ', s.utf32(0)?._1)

    s.push_utf32('\n')
    h.assert_eq[USize](2, s.size())
    h.assert_eq[U8]('\n', s(1)?)
    h.assert_eq[U32]('\n', s.utf32(1)?._1)

    s = String.create()
    s.push_utf32(0xA9) // (c)
    h.assert_eq[USize](2, s.size())
    h.assert_eq[U8](0xC2, s(0)?)
    h.assert_eq[U8](0xA9, s(1)?)
    h.assert_eq[U32](0xA9, s.utf32(0)?._1)

    s = String.create()
    s.push_utf32(0x4E0C) // a CJK Unified Ideographs which looks like Pi
    h.assert_eq[USize](3, s.size())
    h.assert_eq[U8](0xE4, s(0)?)
    h.assert_eq[U8](0xB8, s(1)?)
    h.assert_eq[U8](0x8C, s(2)?)
    h.assert_eq[U32](0x4E0C, s.utf32(0)?._1)

    s = String.create()
    s.push_utf32(0x2070E) // first character found there: http://www.i18nguy.com/unicode/supplementary-test.html
    h.assert_eq[USize](4, s.size())
    h.assert_eq[U8](0xF0, s(0)?)
    h.assert_eq[U8](0xA0, s(1)?)
    h.assert_eq[U8](0x9C, s(2)?)
    h.assert_eq[U8](0x8E, s(3)?)
    h.assert_eq[U32](0x2070E, s.utf32(0)?._1)

    // ED 9F BF = U+D7FF (last codepoint before surrogates, valid)
    let s_d7ff = String.from_array([0xED; 0x9F; 0xBF])
    h.assert_eq[U32](0xD7FF, s_d7ff.utf32(0)?._1)
    h.assert_eq[U8](3, s_d7ff.utf32(0)?._2)

    // ED A0 80 = U+D800 (first surrogate, invalid per RFC 3629)
    let s_d800 = String.from_array([0xED; 0xA0; 0x80])
    h.assert_eq[U32](0xFFFD, s_d800.utf32(0)?._1)
    h.assert_eq[U8](1, s_d800.utf32(0)?._2)

    // ED BF BF = U+DFFF (last surrogate, invalid per RFC 3629)
    let s_dfff = String.from_array([0xED; 0xBF; 0xBF])
    h.assert_eq[U32](0xFFFD, s_dfff.utf32(0)?._1)
    h.assert_eq[U8](1, s_dfff.utf32(0)?._2)

    // EE 80 80 = U+E000 (first codepoint after surrogates, valid)
    let s_e000 = String.from_array([0xEE; 0x80; 0x80])
    h.assert_eq[U32](0xE000, s_e000.utf32(0)?._1)
    h.assert_eq[U8](3, s_e000.utf32(0)?._2)

class \nodoc\ iso _TestStringFind is UnitTest
  fun name(): String => "builtin/String.find"

  fun apply(h: TestHelper) ? =>
    let s = "-foo-bar-baz-"
    h.assert_eq[ISize](s.find("-")?, 0)
    h.assert_eq[ISize](s.find("-", 1)?, 4)
    h.assert_eq[ISize](s.find("-", 0, 1)?, 4)
    h.assert_eq[ISize](s.find("-bar")?, 4)
    h.assert_eq[ISize](s.find("baz")?, 9)
    h.assert_error({() ? => s.find("xyz")? })
    h.assert_error({() ? => s.find("")? })

    // Needle at the exact end boundary.
    h.assert_eq[ISize]("abc".find("c")?, 2)
    h.assert_eq[ISize]("abc".find("bc")?, 1)
    h.assert_eq[ISize]("abc".find("abc")?, 0)
    h.assert_error({() ? => "abc".find("abcd")? })

    // Needle must not read past _size.
    let v: String val = "abcd".trim(0, 2)
    h.assert_eq[ISize](v.find("ab")?, 0)
    h.assert_eq[ISize](v.find("b")?, 1)
    h.assert_error({() ? => v.find("bc")? })
    h.assert_error({() ? => v.find("cd")? })
    h.assert_error({() ? => v.find("abcd")? })

    // Needle longer than the string.
    h.assert_error({() ? => "a".find("ab")? })
    h.assert_error({() ? => "".find("a")? })

    // Out-of-range negative offset must not overflow the loop guard.
    h.assert_error({() ? => "".find("x", -1)? })
    h.assert_error({() ? => "a".find("xy", -2)? })

class \nodoc\ iso _TestStringRFind is UnitTest
  fun name(): String => "builtin/String.rfind"

  fun apply(h: TestHelper) ? =>
    let s = "-foo-bar-baz-"
    h.assert_eq[ISize](s.rfind("-")?, 12)
    h.assert_eq[ISize](s.rfind("-", -2)?, 8)
    h.assert_eq[ISize](s.rfind("-bar", 7)?, 4)

    // Needle at the exact end boundary.
    h.assert_eq[ISize]("abc".rfind("c")?, 2)
    h.assert_eq[ISize]("abc".rfind("bc")?, 1)
    h.assert_eq[ISize]("abc".rfind("abc")?, 0)
    h.assert_error({() ? => "abc".rfind("abcd")? })

    // Needle must not read past _size.
    let v: String val = "abcd".trim(0, 2)
    h.assert_eq[ISize](v.rfind("ab")?, 0)
    h.assert_eq[ISize](v.rfind("b")?, 1)
    h.assert_error({() ? => v.rfind("bc")? })
    h.assert_error({() ? => v.rfind("cd")? })
    h.assert_error({() ? => v.rfind("abcd")? })

    // Large offset exercises the start-position clamp.
    h.assert_eq[ISize](v.rfind("b", 5)?, 1)

    // Needle longer than the string.
    h.assert_error({() ? => "a".rfind("ab")? })
    h.assert_error({() ? => "".rfind("a")? })

class \nodoc\ iso _TestStringFromArray is UnitTest
  fun name(): String => "builtin/String.from_array"

  fun apply(h: TestHelper) =>
    let s_null = String.from_array(recover ['f'; 'o'; 'o'; 0] end)
    h.assert_eq[String](s_null, "foo\x00")
    h.assert_eq[USize](s_null.size(), 4)

    let s_no_null = String.from_array(recover ['f'; 'o'; 'o'] end)
    h.assert_eq[String](s_no_null, "foo")
    h.assert_eq[USize](s_no_null.size(), 3)

class \nodoc\ iso _TestStringFromIsoArray is UnitTest
  fun name(): String => "builtin/String.from_iso_array"

  fun apply(h: TestHelper) =>
    let s = recover val String.from_iso_array(recover ['f'; 'o'; 'o'] end) end
    h.assert_eq[String](s, "foo")
    h.assert_eq[USize](s.size(), 3)
    h.assert_true((s.space() == 3) xor s.is_null_terminated())

    let s2 =
      recover val
        String.from_iso_array(recover
          ['1'; '1'; '1'; '1'; '1'; '1'; '1'; '1']
        end)
      end
    h.assert_eq[String](s2, "11111111")
    h.assert_eq[USize](s2.size(), 8)
    h.assert_true((s2.space() == 8) xor s2.is_null_terminated())

class \nodoc\ iso _TestStringSpace is UnitTest
  fun name(): String => "builtin/String.space"

  fun apply(h: TestHelper) =>
    // No spare capacity (filled to the allocation): from_iso_array does not add
    // a null terminator, so space() == size().
    let filled =
      String.from_iso_array(recover
        let a = Array[U8]
        a.reserve(40)
        while a.size() < a.space() do a.push('x') end
        a
      end)
    h.assert_eq[USize](filled.size(), filled.space())
    h.assert_false(filled.is_null_terminated())

    // Spare capacity (partly filled): from_iso_array writes a null terminator,
    // so space() > size().
    let spare =
      String.from_iso_array(recover
        let a = Array[U8]
        a.reserve(40)
        var i: USize = 0
        while i < 3 do a.push('x'); i = i + 1 end
        a
      end)
    h.assert_eq[USize](3, spare.size())
    h.assert_true(spare.space() > spare.size())
    h.assert_true(spare.is_null_terminated())

class \nodoc\ iso _TestStringRecalc is UnitTest
  fun name(): String => "builtin/String.recalc"

  fun apply(h: TestHelper) =>
    // No null terminator within the allocation (filled, no spare): recalc finds
    // no null and leaves the size unchanged.
    let no_null: String ref =
      String.from_iso_array(recover
        let a = Array[U8]
        a.reserve(40)
        while a.size() < a.space() do a.push('x') end
        a
      end)
    let filled_size = no_null.size()
    no_null.recalc()
    h.assert_eq[USize](filled_size, no_null.size())

    // Null-terminated content: recalc finds the terminator and sets the size to
    // the content length.
    let s2: String ref = "foobar".clone()
    s2.recalc()
    h.assert_eq[USize](6, s2.size())
    h.assert_true(s2.is_null_terminated())

    // Interior null after truncate: recalc finds the null at index 1.
    let s3: String ref =
      String.from_iso_array(recover ['1'; 0; 0; 0; 0; 0; 0; '1'] end)
    s3.truncate(1)
    s3.recalc()
    h.assert_eq[USize](1, s3.size())
    h.assert_true(s3.is_null_terminated())

class \nodoc\ iso _TestStringTruncate is UnitTest
  fun name(): String => "builtin/String.truncate"

  fun apply(h: TestHelper) =>
    let s =
      recover ref
        String.from_iso_array(recover
          ['1'; '1'; '1'; '1'; '1'; '1'; '1'; '1']
        end)
      end
    // truncate(capacity) fills the string up to its current capacity.
    let cap = s.space()
    s.truncate(cap)
    h.assert_true(s.is_null_terminated())
    h.assert_eq[USize](cap, s.size())

    // truncate(len > capacity) clamps to the allocation; it never reads past it.
    let cap2 = s.space()
    s.truncate(cap2 + 1000)
    h.assert_true(s.is_null_terminated())
    h.assert_true(s.size() >= cap2)
    h.assert_true(s.size() <= (cap2 + 1))

    // truncate(len < size) shrinks to exactly len.
    s.truncate(3)
    h.assert_true(s.is_null_terminated())
    h.assert_eq[USize](3, s.size())
    h.assert_eq[String]("111", s.clone())

class \nodoc\ iso _TestStringReserveMinAlloc is UnitTest
  """
  reserve floors a String's capacity at the runtime allocator's minimum block
  (HEAP_MIN, 32 bytes), so a small reservation does not record a capacity below
  the block the allocator actually returns.
  """
  fun name(): String => "builtin/String.reserve_min_alloc"

  fun apply(h: TestHelper) =>
    let s = String
    s.reserve(1)
    // _alloc is floored to 32. space() is 31 or 32 depending on whether the
    // (uninitialised) null-terminator byte reads as 0, so bound both sides: the
    // lower bound catches a missing floor (without it _alloc would be 2), the
    // upper bound catches over-allocation.
    h.assert_true(s.space() >= 31)
    h.assert_true(s.space() <= 32)

class \nodoc\ iso _TestStringCompactMinAlloc is UnitTest
  """
  compact floors a String's capacity at the minimum block, shrinks genuine
  over-allocations, and never grows the allocation.
  """
  fun name(): String => "builtin/String.compact_min_alloc"

  fun apply(h: TestHelper) =>
    // A large over-allocation shrinks toward the block, but not below it.
    let over = String
    over.reserve(200)             // _alloc = 256
    over.append("abc")
    let over_before = over.space()
    over.compact()
    h.assert_true(over.space() < over_before)
    h.assert_true(over.space() >= 31)

    // Already within the block: compact must not grow.
    let small = String
    small.reserve(1)              // _alloc = 32
    small.append("abc")
    let small_before = small.space()
    small.compact()
    h.assert_true(small.space() <= small_before)
    h.assert_true(small.space() >= 31)

    // Non-power-of-two _alloc from a middle trim_in_place: compact must not grow
    // it. Guards the `target < _alloc` guard against regressing to `!=`, which
    // would grow this case (40 -> 64).
    let trimmed = String
    var i: USize = 0
    while i < 50 do trimmed.push('x'); i = i + 1 end
    trimmed.trim_in_place(5, 45)  // middle trim leaves _alloc = 40 (not pow2)
    let trimmed_before = trimmed.space()
    trimmed.compact()
    h.assert_true(trimmed.space() <= trimmed_before)

class \nodoc\ iso _TestArrayReserveMinAlloc is UnitTest
  """
  reserve floors an Array's capacity at the minimum block (32 bytes). Small
  element types are raised to fill the block; element types whose existing
  8-element minimum already meets or exceeds the block are unchanged.
  """
  fun name(): String => "builtin/Array.reserve_min_alloc"

  fun apply(h: TestHelper) =>
    h.assert_eq[USize](32, Array[U8].>reserve(1).space())   // raised 8 -> 32
    h.assert_eq[USize](16, Array[U16].>reserve(1).space())  // raised 8 -> 16
    h.assert_eq[USize](8, Array[U32].>reserve(1).space())   // unchanged (= 8)
    h.assert_eq[USize](8, Array[U64].>reserve(1).space())   // unchanged (4 < 8)

class \nodoc\ iso _TestArrayCompactMinAlloc is UnitTest
  """
  compact floors an Array's capacity at the minimum block, shrinks genuine
  over-allocations, and never grows — including a non-power-of-two capacity left
  by trim_in_place.
  """
  fun name(): String => "builtin/Array.compact_min_alloc"

  fun apply(h: TestHelper) =>
    // A large over-allocation shrinks to the block, not below it.
    let over = Array[U8]
    over.reserve(200)             // _alloc = 256
    over.push(0)
    let over_before = over.space()
    over.compact()
    h.assert_true(over.space() < over_before)
    h.assert_eq[USize](32, over.space())

    // Already at the block: compact must not grow.
    let small = Array[U8]
    small.reserve(1)              // _alloc = 32
    small.push(0)
    h.assert_eq[USize](32, small.space())
    small.compact()
    h.assert_eq[USize](32, small.space())

    // Non-power-of-two _alloc from trim_in_place: compact must not grow it.
    // Guards the `target < _alloc` guard against regressing to `!=`, which would
    // grow this case (48 -> 64).
    let trimmed = Array[U8]
    trimmed.reserve(40)           // _alloc = 64
    var i: USize = 0
    while i < 64 do trimmed.push(0); i = i + 1 end
    trimmed.trim_in_place(16, 64) // _alloc -> 48 (not a power of two), size 48
    let trimmed_before = trimmed.space()
    h.assert_eq[USize](48, trimmed_before)
    trimmed.compact()
    h.assert_true(trimmed.space() <= trimmed_before)

    // Non-power-of-two _alloc with small content: compact shrinks it to the
    // block (the shrink branch reached from a non-power-of-two capacity).
    let shrink = Array[U8]
    shrink.reserve(200)           // _alloc = 256
    var j: USize = 0
    while j < 200 do shrink.push(0); j = j + 1 end
    shrink.trim_in_place(190, 200) // _alloc -> 66 (not a power of two), size 10
    h.assert_eq[USize](66, shrink.space())
    shrink.compact()
    h.assert_eq[USize](32, shrink.space()) // shrank from 66 to the 32-byte block

class \nodoc\ iso _TestStringCreateMinAlloc is UnitTest
  """
  String's size-taking constructor floors capacity at the allocator's minimum
  block (32 bytes), the same as reserve.
  """
  fun name(): String => "builtin/String.create_min_alloc"

  fun apply(h: TestHelper) =>
    // String(1) allocates a 32-byte block and is null-terminated, so space() is
    // _alloc - 1 = 31. Without the floor _alloc would be 2, giving space() 1.
    h.assert_eq[USize](31, String(1).space())
    // from_utf32 (a fresh copy/encode constructor) floors too.
    h.assert_eq[USize](31, String.from_utf32('a').space())

class \nodoc\ iso _TestArrayCreateMinAlloc is UnitTest
  """
  Array's size-taking constructors (create, init) floor capacity at the minimum
  block (32 bytes), the same as reserve. An empty array allocates nothing.
  """
  fun name(): String => "builtin/Array.create_min_alloc"

  fun apply(h: TestHelper) =>
    h.assert_eq[USize](32, Array[U8](1).space())          // raised 8 -> 32
    h.assert_eq[USize](16, Array[U16](1).space())         // raised 8 -> 16
    h.assert_eq[USize](8, Array[U32](1).space())          // unchanged (= 8)
    h.assert_eq[USize](8, Array[U64](1).space())          // unchanged (4 < 8)
    h.assert_eq[USize](32, Array[U8].init(0, 1).space())  // init floors too
    h.assert_eq[USize](0, Array[U8].space())              // empty: no allocation

struct \nodoc\ _InitStruct
  var x: U8 = 0

class \nodoc\ _InitClass
  var x: U8 = 0

class \nodoc\ iso _TestArrayInit is UnitTest
  """
  Array.init puts the same value in each place of the array.
  """
  fun name(): String => "builtin/Array.init"

  fun apply(h: TestHelper) ? =>
    h.assert_array_eq[U8]([7; 7; 7], Array[U8].init(7, 3))
    h.assert_eq[USize](0, Array[U8].init(7, 0).size())

    let objects = Array[_InitClass].init(_InitClass, 2)
    objects(0)?.x = 5
    h.assert_eq[U8](5, objects(1)?.x)

    let structs = Array[_InitStruct].init(_InitStruct, 2)
    structs(0)?.x = 6
    h.assert_eq[U8](6, structs(1)?.x)

    let tags = Array[_InitClass tag].init(_InitClass, 2)
    h.assert_is[_InitClass tag](tags(0)?, tags(1)?)

    let functions = Array[@{(): U8}].init(@{(): U8 => 7}, 2)
    h.assert_eq[U8](7, functions(1)?())

    // An iso can't be in two places, but a None can.
    let slots = Array[(_InitClass iso | None)].init[None](None, 2)
    h.assert_eq[USize](2, slots.size())
    match slots(1)? = recover _InitClass end
    | let c: _InitClass iso => h.fail("expected None")
    | None => None
    end

class \nodoc\ iso _TestStringChop is UnitTest
  """
  Test chopping a string
  """
  fun name(): String => "builtin/String.chop"

  fun apply(h: TestHelper) =>
    case(h, "0123", "456", "0123456".clone(), 4)
    case(h, "012345", "6", "0123456".clone(), 6)
    case(h, "0", "123456", "0123456".clone(), 1)
    case(h, "0123456", "", "0123456".clone(), 7)
    case(h, "", "0123456", "0123456".clone(), 0)
    case(h, "0123", "456", "0123456789".clone().chop(7)._1, 4)
    case(h, "3456", "789", "0123456789".clone().chop(3)._2, 4)
    case(h, "0123456", "", "0123456".clone(), 10)

  fun case(
    h: TestHelper,
    expected_left: String,
    expected_right: String,
    orig: String iso,
    split_point: USize)
  =>
    let original: String tag = orig
    let base = orig.cpointer().usize()
    (let left: String iso, let right: String iso) = (consume orig).chop(split_point)
    h.assert_is[String tag](original, left)
    if left.size() > 0 then
      h.assert_eq[USize](base, left.cpointer().usize())
    end
    if right.size() > 0 then
      h.assert_eq[USize](base + split_point, right.cpointer().usize())
      h.assert_true(
        (left.cpointer().usize() + left.space()) <= (base + split_point))
    end
    h.assert_eq[String box](expected_left, consume left)
    h.assert_eq[String box](expected_right, consume right)

class \nodoc\ iso _TestStringChopWithPush is UnitTest
  """
  Test chopping a string then pushing to the left side
  """
  fun name(): String => "builtin/String.chop_with_push"

  fun apply(h: TestHelper) =>
    let catdog = "catdog".clone()
    (let cat, let dog) = (consume catdog).chop(3)
    cat.push('s')
    h.assert_eq[String box]("cats", consume cat)
    h.assert_eq[String box]("dog", consume dog)

class \nodoc\ iso _TestStringRepeatStr is UnitTest
  """
  Test repeating a string
  """
  fun name(): String => "builtin/String.repeat_str"

  fun apply(h: TestHelper) =>
    h.assert_eq[String box]("", "123".repeat_str(0))
    h.assert_eq[String box]("123", "123".repeat_str(1))
    h.assert_eq[String box]("123123", "123".repeat_str(2))
    h.assert_eq[String box]("123123123", "123".repeat_str(3))
    h.assert_eq[String box]("123123123123", "123".repeat_str(4))
    h.assert_eq[String box]("123123123123123", "123".repeat_str(5))
    h.assert_eq[String box]("123123123123123123", "123".repeat_str(6))
    h.assert_eq[String box]("123, 123, 123, 123, 123, 123",
      "123".repeat_str(6, ", "))
    h.assert_eq[String box]("123123123123123123", "123" * 6)

class \nodoc\ iso _TestStringConcatOffsetLen is UnitTest
  """
  Test String.concat working correctly for non-default offset and len arguments
  """
  fun name(): String => "builtin/String.concat"

  fun apply(h: TestHelper) =>
    h.assert_eq[String](recover String.>concat("ABCD".values(), 1, 2) end, "BC")

class \nodoc\ iso _TestStringFromCPointer is UnitTest
  """
  Test creating a string from a pointer
  """
  fun name(): String => "builtin/String.from_cpointer"

  fun apply(h: TestHelper) =>
    let str = String.from_cpointer(Pointer[U8], 1, 1)
    h.assert_eq[USize](0, str.size())

class \nodoc\ iso _TestArrayAppend is UnitTest
  fun name(): String => "builtin/Array.append"

  fun apply(h: TestHelper) ? =>
    var a = ["one"; "two"; "three"]
    var b = ["four"; "five"; "six"]
    a.append(b)
    h.assert_eq[USize](a.size(), 6)
    h.assert_eq[String]("one", a(0)?)
    h.assert_eq[String]("two", a(1)?)
    h.assert_eq[String]("three", a(2)?)
    h.assert_eq[String]("four", a(3)?)
    h.assert_eq[String]("five", a(4)?)
    h.assert_eq[String]("six", a(5)?)

    a = ["one"; "two"; "three"]
    b = ["four"; "five"; "six"]
    a.append(b, 1)
    h.assert_eq[USize](a.size(), 5)
    h.assert_eq[String]("one", a(0)?)
    h.assert_eq[String]("two", a(1)?)
    h.assert_eq[String]("three", a(2)?)
    h.assert_eq[String]("five", a(3)?)
    h.assert_eq[String]("six", a(4)?)

    a = ["one"; "two"; "three"]
    b = ["four"; "five"; "six"]
    a.append(b, 1, 1)
    h.assert_eq[USize](a.size(), 4)
    h.assert_eq[String]("one", a(0)?)
    h.assert_eq[String]("two", a(1)?)
    h.assert_eq[String]("three", a(2)?)
    h.assert_eq[String]("five", a(3)?)

class \nodoc\ iso _TestArrayConcat is UnitTest
  fun name(): String => "builtin/Array.concat"

  fun apply(h: TestHelper) ? =>
    var a = ["one"; "two"; "three"]
    var b = ["four"; "five"; "six"]
    a.concat(b.values())
    h.assert_eq[USize](a.size(), 6)
    h.assert_eq[String]("one", a(0)?)
    h.assert_eq[String]("two", a(1)?)
    h.assert_eq[String]("three", a(2)?)
    h.assert_eq[String]("four", a(3)?)
    h.assert_eq[String]("five", a(4)?)
    h.assert_eq[String]("six", a(5)?)

    a = ["one"; "two"; "three"]
    b = ["four"; "five"; "six"]
    a.concat(b.values(), 1)
    h.assert_eq[USize](a.size(), 5)
    h.assert_eq[String]("one", a(0)?)
    h.assert_eq[String]("two", a(1)?)
    h.assert_eq[String]("three", a(2)?)
    h.assert_eq[String]("five", a(3)?)
    h.assert_eq[String]("six", a(4)?)

    a = ["one"; "two"; "three"]
    b = ["four"; "five"; "six"]
    a.concat(b.values(), 1, 1)
    h.assert_eq[USize](a.size(), 4)
    h.assert_eq[String]("one", a(0)?)
    h.assert_eq[String]("two", a(1)?)
    h.assert_eq[String]("three", a(2)?)
    h.assert_eq[String]("five", a(3)?)

class \nodoc\ iso _TestArrayConcatIteratorChangesArray is UnitTest
  """
  An iterator can change the array that Array.concat adds its elements to.
  """
  fun name(): String => "builtin/Array.concat.iterator_changes_array"

  fun apply(h: TestHelper) =>
    let compacting = _concat(h, {(a, n) => if n == 0 then a.compact() end })
    h.assert_array_eq[U8](Array[U8].init('X', 64), compacting, "compact")

    let growing = _concat(h, {(a, n) => if n < 64 then a.push('P') end })
    h.assert_eq[USize](128, growing.size(), "push")
    h.assert_eq[USize](64, _count(growing, 'X'), "push")
    h.assert_eq[USize](64, _count(growing, 'P'), "push")

    let shrinking =
      _concat(h, {(a, n) => if n == 32 then a.clear(); a.compact() end })
    h.assert_array_eq[U8](Array[U8].init('X', 32), shrinking, "clear")

    // The array's own iterator doesn't end while the array grows.
    let own: Array[U8] = [1; 2; 3]
    own.concat(own.values(), 0, 5)
    h.assert_array_eq[U8]([1; 2; 3; 1; 2; 3; 1; 2], own, "own values")

  fun _concat(
    h: TestHelper,
    change: {(Array[U8], USize)} val)
    : Array[U8]
  =>
    let array = Array[U8]
    let iterator = _ArrayChangingIterator(array, change)
    array.concat(iterator, 0, 64)
    for other in iterator.others.values() do
      h.assert_eq[USize](other.size(), _count(other, 'N'), "another array")
    end
    array

  fun _count(array: Array[U8], value: U8): USize =>
    var count: USize = 0
    for element in array.values() do
      if element == value then count = count + 1 end
    end
    count

class \nodoc\ _ArrayChangingIterator is Iterator[U8]
  """
  Calls `change` with the array and the index before it returns each element,
  and then makes other arrays, which can get memory that the array gave up.
  """
  let _array: Array[U8]
  let _change: {(Array[U8], USize)} val
  let others: Array[Array[U8]] = Array[Array[U8]]
  var _index: USize = 0

  new create(array: Array[U8], change: {(Array[U8], USize)} val) =>
    _array = array
    _change = change

  fun ref has_next(): Bool =>
    true

  fun ref next(): U8 =>
    _change(_array, _index = _index + 1)
    others.push(Array[U8].init('N', 32))
    'X'

class \nodoc\ iso _TestArraySlice is UnitTest
  """
  Test slicing arrays.
  """
  fun name(): String => "builtin/Array.slice"

  fun apply(h: TestHelper) ? =>
    let a = ["one"; "two"; "three"; "four"; "five"]

    let b = a.slice(1, 4)
    h.assert_eq[USize](b.size(), 3)
    h.assert_eq[String]("two", b(0)?)
    h.assert_eq[String]("three", b(1)?)
    h.assert_eq[String]("four", b(2)?)

    let c = a.slice(0, 5, 2)
    h.assert_eq[USize](c.size(), 3)
    h.assert_eq[String]("one", c(0)?)
    h.assert_eq[String]("three", c(1)?)
    h.assert_eq[String]("five", c(2)?)

    let d = a.reverse()
    h.assert_eq[USize](d.size(), 5)
    h.assert_eq[String]("five", d(0)?)
    h.assert_eq[String]("four", d(1)?)
    h.assert_eq[String]("three", d(2)?)
    h.assert_eq[String]("two", d(3)?)
    h.assert_eq[String]("one", d(4)?)

    let e = a.permute(Range[USize].through(4, 0, 2))?
    h.assert_eq[USize](e.size(), 3)
    h.assert_eq[String]("five", e(0)?)
    h.assert_eq[String]("three", e(1)?)
    h.assert_eq[String]("one", e(2)?)

class \nodoc\ iso _TestArrayTrim is UnitTest
  """
  Test trimming part of an array.
  """
  fun name(): String => "builtin/Array.trim"

  fun apply(h: TestHelper) =>
    let orig: Array[U8] val = [0; 1; 2; 3; 4; 5; 6]
    h.assert_array_eq[U8]([4; 5], orig.trim(4, 6))
    h.assert_eq[USize](2, orig.trim(4, 6).space())                 // bounded
    h.assert_array_eq[U8]([4; 5; 6], orig.trim(4, 7))
    h.assert_eq[USize](orig.space() - 4, orig.trim(4, 7).space())  // to-end
    h.assert_array_eq[U8]([4; 5; 6], orig.trim(4))
    h.assert_eq[USize](orig.space() - 4, orig.trim(4).space())
    h.assert_array_eq[U8](Array[U8], orig.trim(4, 4))
    h.assert_eq[USize](0, orig.trim(4, 4).space())                 // empty (Array.create(0))
    h.assert_array_eq[U8](Array[U8], orig.trim(4, 1))
    h.assert_eq[USize](0, orig.trim(4, 1).space())

    // > 32 bytes
    let big: Array[U8] val = recover val Array[U8].init(0, 40) end
    h.assert_eq[USize](2, big.trim(4, 6).space())                  // bounded
    h.assert_eq[USize](big.space() - 4, big.trim(4).space())       // to-end

class \nodoc\ iso _TestArrayTrimInPlace is UnitTest
  """
  Test trimming part of an array in place.
  """
  fun name(): String => "builtin/Array.trim_in_place"

  fun apply(h: TestHelper) =>
    case(h, [4; 5], [0; 1; 2; 3; 4; 5; 6], 4, 6)
    case(h, [4; 5; 6], [0; 1; 2; 3; 4; 5; 6], 4, 7)
    case(h, [4; 5; 6], [0; 1; 2; 3; 4; 5; 6], 4)
    case(h, Array[U8], [0; 1; 2; 3; 4; 5; 6], 4, 4)
    case(h, Array[U8], [0; 1; 2; 3; 4; 5; 6], 4, 1)
    case(h, Array[U8], Array[U8].init(8, 1024), 1024)

  fun case(
    h: TestHelper,
    expected: Array[U8],
    orig: Array[U8],
    from: USize,
    to: USize = -1)
  =>
    let copy: Array[U8] ref = orig.clone()
    let pre_trim_pagemap = @ponyint_pagemap_get_chunk(copy.cpointer())
    copy.trim_in_place(from, to)
    h.assert_array_eq[U8](expected, copy)
    h.assert_true(copy.space() >= copy.size())
    let post_trim_pagemap = @ponyint_pagemap_get_chunk(copy.cpointer())
    if copy.size() == 0 then
      h.assert_eq[USize](0, post_trim_pagemap.usize())
    else
      h.assert_eq[USize](pre_trim_pagemap.usize(), post_trim_pagemap.usize())
    end

class \nodoc\ iso _TestArrayTrimInPlaceWithAppend is UnitTest
  """
  Test trimming part of a array in place then append and trim again

  Verifies we don't get a segfault similar to String and...
  https://github.com/ponylang/ponyc/issues/1996
  """
  fun name(): String => "builtin/Array.trim_in_place_with_append"

  fun apply(h: TestHelper) =>
    let a: Array[U8] = [0; 1; 2; 3; 4; 5; 6]
    let big: Array[U8] val = recover val Array[U8].init(U8(1), 12_000) end
    a.trim_in_place(a.size())
    h.assert_array_eq[U8]([], a)
    a.append(big)
    a.trim_in_place(a.size())
    h.assert_array_eq[U8]([], a)
    a.append([0; 10])
    h.assert_array_eq[U8]([0; 10], a)

class \nodoc\ iso _TestArrayInsert is UnitTest
  """
  Test inserting new element into array
  """
  fun name(): String => "builtin/Array.insert"

  fun apply(h: TestHelper) ? =>
    let a = ["one"; "three"]
    a.insert(0, "zero")?
    h.assert_array_eq[String](["zero"; "one"; "three"], a)

    let b = ["one"; "three"]
    b.insert(1, "two")?
    h.assert_array_eq[String](["one"; "two"; "three"], b)

    let c = ["one"; "three"]
    c.insert(2, "four")?
    h.assert_array_eq[String](["one"; "three"; "four"], c)

    h.assert_error({() ? => ["one"; "three"].insert(3, "invalid")? })

trait \nodoc\ _ArrayUpdateProperty[T: (UnsignedInteger[T] val & Number)]
  is Property[(T, T)]

  fun _update(data: Array[U8], offset: USize, value: T): T ?

  fun ref property(sample: (T, T), h: PropertyHelper) ? =>
    let width = T(0).bytewidth()
    let mixed = T.from[U128](0x0123456789ABCDEF_FEDCBA9876543210)
    for (old, value) in
      [sample; (T(0), T.max_value()); (T.max_value(), T(0))
        (mixed, not mixed)].values()
    do
      for offset in Range[USize].till(0, width + 2) do
        _check_write(old, value, (width * 2) + 1, offset, h)?
      end
      _check_write(old, value, width, 0, h)?
      _check_write(old, value, width + 1, 1, h)?
    end

    for size in [USize(0); width - 1; width; width + 1].values() do
      let first_invalid = if size < width then USize(0)
        else (size - width) + 1 end
      for offset in [first_invalid; size; size + 1].values() do
        let data = Array[U8].init(0xA5, size)
          .>reserve(size + 1 + width)
        h.assert_true(data.space() >= (size + 1 + width))
        var rejected = false
        try
          _update(data, offset, T(0))?
        else
          rejected = true
        end
        h.assert_true(rejected, "out-of-bounds write")
        h.assert_eq[USize](size, data.size(), "size after rejection")
        for i in Range[USize].till(0, size) do
          h.assert_eq[U8](0xA5, data(i)?, "byte after rejection")
        end
      end
    end

  fun _check_write(old: T, value: T, size: USize, offset: USize,
    h: PropertyHelper) ?
  =>
    let width = T(0).bytewidth()
    let data = Array[U8].init(0xA5, size)
    for i in Range[USize].till(0, width) do
      data(offset + i)? = _byte(old, i)
    end

    h.assert_eq[T](old, _update(data, offset, value)?, "previous value")
    h.assert_eq[USize](size, data.size(), "size after write")
    for i in Range[USize].till(0, size) do
      if (i >= offset) and (i < (offset + width)) then
        h.assert_eq[U8](_byte(value, i - offset), data(i)?, "written byte")
      else
        h.assert_eq[U8](0xA5, data(i)?, "untouched byte")
      end
    end
    h.assert_eq[T](value, _update(data, offset, old)?, "second previous value")

  fun _byte(value: T, index: USize): U8 =>
    let shift = if Platform.littleendian() then index * 8
      else (T(0).bytewidth() - 1 - index) * 8 end
    (value >> T.from[USize](shift)).u8()

class \nodoc\ iso _ArrayUpdateU16Property is _ArrayUpdateProperty[U16]
  fun name(): String => "builtin/Array.update_u16"
  fun gen(): Generator[(U16, U16)] =>
    Generators.zip2[U16, U16](Generators.u16(), Generators.u16())

  fun _update(data: Array[U8], offset: USize, value: U16): U16 ? =>
    data.update_u16(offset, value)?

class \nodoc\ iso _ArrayUpdateU32Property is _ArrayUpdateProperty[U32]
  fun name(): String => "builtin/Array.update_u32"
  fun gen(): Generator[(U32, U32)] =>
    Generators.zip2[U32, U32](Generators.u32(), Generators.u32())

  fun _update(data: Array[U8], offset: USize, value: U32): U32 ? =>
    data.update_u32(offset, value)?

class \nodoc\ iso _ArrayUpdateU64Property is _ArrayUpdateProperty[U64]
  fun name(): String => "builtin/Array.update_u64"
  fun gen(): Generator[(U64, U64)] =>
    Generators.zip2[U64, U64](Generators.u64(), Generators.u64())

  fun _update(data: Array[U8], offset: USize, value: U64): U64 ? =>
    data.update_u64(offset, value)?

class \nodoc\ iso _ArrayUpdateU128Property is _ArrayUpdateProperty[U128]
  fun name(): String => "builtin/Array.update_u128"
  fun gen(): Generator[(U128, U128)] =>
    Generators.zip2[U128, U128](Generators.u128(), Generators.u128())

  fun _update(data: Array[U8], offset: USize, value: U128): U128 ? =>
    data.update_u128(offset, value)?

class \nodoc\ iso _TestArrayKeysRewind is UnitTest
  """
  Test rewinding an ArrayKeys object
  """
  fun name(): String => "builtin/ArrayKeys.rewind"

  fun apply(h: TestHelper) ? =>
    let av = [as U32: 1; 2; 3; 4].keys()

    h.assert_eq[USize](0, av.next()?)
    h.assert_eq[USize](1, av.next()?)
    h.assert_eq[USize](2, av.next()?)
    h.assert_eq[USize](3, av.next()?)
    h.assert_eq[Bool](false, av.has_next())

    av.rewind()

    h.assert_eq[Bool](true, av.has_next())
    h.assert_eq[USize](0, av.next()?)
    h.assert_eq[USize](1, av.next()?)
    h.assert_eq[USize](2, av.next()?)
    h.assert_eq[USize](3, av.next()?)
    h.assert_eq[Bool](false, av.has_next())

class \nodoc\ iso _TestArrayValuesRewind is UnitTest
  """
  Test rewinding an ArrayValues object
  """
  fun name(): String => "builtin/ArrayValues.rewind"

  fun apply(h: TestHelper) ? =>
    let av = [as U32: 1; 2; 3; 4].values()

    h.assert_eq[U32](1, av.next()?)
    h.assert_eq[U32](2, av.next()?)
    h.assert_eq[U32](3, av.next()?)
    h.assert_eq[U32](4, av.next()?)
    h.assert_eq[Bool](false, av.has_next())

    av.rewind()

    h.assert_eq[Bool](true, av.has_next())
    h.assert_eq[U32](1, av.next()?)
    h.assert_eq[U32](2, av.next()?)
    h.assert_eq[U32](3, av.next()?)
    h.assert_eq[U32](4, av.next()?)
    h.assert_eq[Bool](false, av.has_next())

class \nodoc\ iso _TestArrayPairsRewind is UnitTest
  """
  Test rewinding an ArrayPairs object
  """
  fun name(): String => "builtin/ArrayPairs.rewind"

  fun apply(h: TestHelper) ? =>
    let av = [as U32: 1; 2; 3; 4].pairs()

    var idx: USize = 0
    var v: U32 = 1
    while av.has_next() do
      (let idx': USize, let v': U32) = av.next()?
      h.assert_eq[USize](idx, idx')
      h.assert_eq[U32](v, v')
      idx = idx + 1
      v = v + 1
    end
    h.assert_eq[Bool](false, av.has_next())
    h.assert_eq[USize](4, idx)

    av.rewind()
    idx = 0
    v = 1

    while av.has_next() do
      (let idx': USize, let v': U32) = av.next()?
      h.assert_eq[USize](idx, idx')
      h.assert_eq[U32](v, v')
      idx = idx + 1
      v = v + 1
    end
    h.assert_eq[Bool](false, av.has_next())
    h.assert_eq[USize](4, idx)

class \nodoc\ _FindTestCls
  let i: ISize
  new create(i': ISize = 0) => i = i'
  fun eq(other: _FindTestCls box): Bool => i == other.i

class \nodoc\ iso _TestArrayFind is UnitTest
  """
  Test finding elements in an array.
  """
  fun name(): String => "builtin/Array.find"

  fun apply(h: TestHelper) ? =>
    let a = [as ISize: 0; 1; 2; 3; 4; 1]
    h.assert_eq[USize](1, a.find(1)?)
    h.assert_eq[USize](5, a.find(1 where offset = 3)?)
    h.assert_eq[USize](5, a.find(1 where nth = 1)?)
    h.assert_error({() ? => a.find(6)? })
    h.assert_eq[USize](2, a.find(1 where predicate = {(l, r) => l > r })?)
    h.assert_eq[USize](0, a.find(0 where
      predicate = {(l, r) => (l % 3) == r })?)
    h.assert_eq[USize](3, a.find(0 where
      predicate = {(l, r) => (l % 3) == r }, nth = 1)?)
    h.assert_error(
      {() ? =>
        a.find(0 where predicate = {(l, r) => (l % 3) == r }, nth = 2)?
      })

    h.assert_eq[USize](5, a.rfind(1)?)
    h.assert_eq[USize](1, a.rfind(1 where offset = 3)?)
    h.assert_eq[USize](1, a.rfind(1 where nth = 1)?)
    h.assert_error({() ? => a.rfind(6)? })
    h.assert_eq[USize](4, a.rfind(1 where predicate = {(l, r) => l > r })?)
    h.assert_eq[USize](3, a.rfind(0 where
      predicate = {(l, r) => (l % 3) == r })?)
    h.assert_eq[USize](0, a.rfind(0 where
      predicate = {(l, r) => (l % 3) == r }, nth = 1)?)
    h.assert_error(
      {() ? =>
        a.rfind(0 where
          predicate = {(l, r) => (l % 3) == r },
          nth = 2)?
      })

    var b = Array[_FindTestCls]
    let c = _FindTestCls
    b.push(c)
    h.assert_error({() ? => b.find(_FindTestCls)? })
    h.assert_eq[USize](0, b.find(c)?)
    h.assert_eq[USize](0, b.find(_FindTestCls where
      predicate = {(l, r) => l == r })?)

class \nodoc\ iso _TestArraySwapElements is UnitTest
  """
  Test swapping array elements
  """

  fun name(): String => "builtin/Array.swap_elements"

  fun apply(h: TestHelper)? =>
    let array = [as I32: 0; 1]
    let expected = [as I32: 1; 0]
    array.swap_elements(0, 1)?
    h.assert_array_eq[I32](expected, array)

    array.swap_elements(0, 0)?
    h.assert_array_eq[I32](expected, array)

    let singleton = [as I32: 42]
    singleton.swap_elements(0, 0)?
    h.assert_array_eq[I32]([as I32: 42], singleton)

    _test_error_cases(h)

  fun _test_error_cases(h: TestHelper) =>
    h.assert_error({()? =>
      Array[I32](0).swap_elements(0, 0)?
    })
    h.assert_error({()? =>
      Array[I32](0).swap_elements(0, 1)?
    })
    h.assert_error({()? =>
      Array[I32](0).swap_elements(1, 0)?
    })
    h.assert_error({()? =>
      [as I32: 1; 2; 3].swap_elements(3, 4)?
    })

class \nodoc\ iso _TestArrayChop is UnitTest
  """
  Test chopping an array
  """
  fun name(): String => "builtin/Array.chop"

  fun apply(h: TestHelper) =>
    case(h, [0; 1; 2; 3], [4; 5; 6], recover [0; 1; 2; 3; 4; 5; 6] end, 4)
    case(h, [0; 1; 2; 3; 4; 5], [6], recover [0; 1; 2; 3; 4; 5; 6] end, 6)
    case(h, [0], [1; 2; 3; 4; 5; 6], recover [0; 1; 2; 3; 4; 5; 6] end, 1)
    case(h, [0; 1; 2; 3; 4; 5; 6], Array[U8], recover [0; 1; 2; 3; 4; 5; 6] end, 7)
    case(h, Array[U8], [0; 1; 2; 3; 4; 5; 6], recover [0; 1; 2; 3; 4; 5; 6] end, 0)
    case(h, [0; 1; 2; 3; 4; 5; 6], Array[U8], recover [0; 1; 2; 3; 4; 5; 6] end, 10)
    case(h, [0; 1; 2; 3], [4; 5; 6],
      (recover [as U8: 0; 1; 2; 3; 4; 5; 6; 7; 8; 9] end).chop(7)._1, 4)
    case(h, [3; 4; 5; 6], [7; 8; 9],
      (recover [as U8: 0; 1; 2; 3; 4; 5; 6; 7; 8; 9] end).chop(3)._2, 4)

  fun case(
    h: TestHelper,
    expected_left: Array[U8],
    expected_right: Array[U8],
    orig: Array[U8] iso,
    split_point: USize)
  =>
    let original: Array[U8] tag = orig
    let base = orig.cpointer().usize()
    (let left: Array[U8] iso, let right: Array[U8] iso) = (consume orig).chop(split_point)
    h.assert_is[Array[U8] tag](original, left)
    if left.size() > 0 then
      h.assert_eq[USize](base, left.cpointer().usize())
    end
    if right.size() > 0 then
      h.assert_eq[USize](base + split_point, right.cpointer().usize())
      h.assert_true(
        (left.cpointer().usize() + left.space()) <= (base + split_point))
    end
    h.assert_array_eq[U8](expected_left, consume left)
    h.assert_array_eq[U8](expected_right, consume right)

interface \nodoc\ val _HasCreate
  """
  An interface with a constructor. It isn't a concrete type, so it can't be the
  type argument for a constructable constraint.
  """
  new val create()

primitive \nodoc\ _ChopElement is _HasCreate

class \nodoc\ iso _TestArrayChopOfInterface is UnitTest
  """
  Chop an array whose elements have an interface type with a constructor.
  """
  fun name(): String => "builtin/Array.chop_of_interface"

  fun apply(h: TestHelper) =>
    let array = recover iso Array[_HasCreate] end
    array.push(_ChopElement)
    array.push(_ChopElement)
    array.push(_ChopElement)
    (let left, let right) = (consume array).chop(1)
    h.assert_eq[USize](1, left.size())
    h.assert_eq[USize](2, right.size())

class \nodoc\ iso _TestArrayChopWithPush is UnitTest
  """
  Test chopping an array with a subsequent push to the left side
  """
  fun name(): String => "builtin/Array.chop_with_push"

  fun apply(h: TestHelper) =>
    let catdog: Array[U8] iso = recover iso ['c'; 'a'; 't'; 'd'; 'o'; 'g'] end
    (let cat, let dog) = (consume catdog).chop(3)
    cat.push('s')
    h.assert_array_eq[U8](['c'; 'a'; 't'; 's'], consume cat)
    h.assert_array_eq[U8](['d'; 'o'; 'g'], consume dog)

class \nodoc\ iso _TestArrayFromCPointer is UnitTest
  """
  Test creating an array from a pointer
  """
  fun name(): String => "builtin/Array.from_cpointer"

  fun apply(h: TestHelper) =>
    let arr = Array[U8].from_cpointer(Pointer[U8], 1, 1)
    h.assert_eq[USize](0, arr.size())

class \nodoc\ iso _TestArrayCopyFrom is UnitTest
  fun name(): String => "builtin/Array.copy_from"

  fun apply(h: TestHelper) =>
    // Copy entire source into empty destination
    let src1: Array[U8] = [1; 2; 3; 4; 5]
    let dst1: Array[U8] = []
    dst1.copy_from(src1, 0, 0, 5)
    h.assert_array_eq[U8]([1; 2; 3; 4; 5], dst1)

    // Copy from a nonzero source offset
    let src2: Array[U8] = [1; 2; 3; 4; 5]
    let dst2: Array[U8] = []
    dst2.copy_from(src2, 2, 0, 3)
    h.assert_array_eq[U8]([3; 4; 5], dst2)

    // Copy into the middle of destination, growing it
    let src3: Array[U8] = [10; 20; 30]
    let dst3: Array[U8] = [1; 2; 3]
    dst3.copy_from(src3, 0, 1, 2)
    h.assert_array_eq[U8]([1; 10; 20], dst3)

    // len exceeds available source bytes — clamps to what's available
    let src4: Array[U8] = [1; 2; 3]
    let dst4: Array[U8] = []
    dst4.copy_from(src4, 1, 0, 100)
    h.assert_array_eq[U8]([2; 3], dst4)

    // src_idx out of bounds — no-op
    let src5: Array[U8] = [1; 2; 3]
    let dst5: Array[U8] = [9; 8; 7]
    dst5.copy_from(src5, 10, 0, 1)
    h.assert_array_eq[U8]([9; 8; 7], dst5)

    // len is zero — no-op
    let src6: Array[U8] = [1; 2; 3]
    let dst6: Array[U8] = [9; 8; 7]
    dst6.copy_from(src6, 0, 0, 0)
    h.assert_array_eq[U8]([9; 8; 7], dst6)

    // Copy past end of destination — grows it
    let src7: Array[U8] = [42]
    let dst7: Array[U8] = [1; 2; 3]
    dst7.copy_from(src7, 0, 5, 1)
    h.assert_eq[USize](6, dst7.size())
    h.assert_eq[U8](1, try dst7(0)? else 0 end)
    h.assert_eq[U8](42, try dst7(5)? else 0 end)

    // Empty source — no-op
    let src8: Array[U8] = []
    let dst8: Array[U8] = [1; 2; 3]
    dst8.copy_from(src8, 0, 0, 5)
    h.assert_array_eq[U8]([1; 2; 3], dst8)

class \nodoc\ iso _TestCopyIntoItself is UnitTest
  """
  The source and the target are in the same object, and can overlap.
  """
  fun name(): String => "builtin/CopyIntoItself"

  fun apply(h: TestHelper) ? =>
    for size in [as USize: 3; 20; 300; 5_000].values() do
      let text =
        recover val
          let t = String(size)
          for i in Range[USize].till(0, size) do t.push('a' + (i % 26).u8()) end
          t
        end
      for shift in [as USize: 1; 2; 8; 17; 64].values() do
        if shift >= size then continue end
        _string(h, text, shift)
        _array(h, text, shift, 0)?
        _array(h, text, 0, shift)?
      end
    end

  fun _string(h: TestHelper, text: String, offset: USize) =>
    let at = offset.isize()
    let s: String ref = text.clone()
    s.insert_in_place(at, s)
    let expected: String =
      text.substring(0, at) + text + text.substring(at)
    h.assert_true(
      s == expected,
      "insert " + text.size().string() + " at " + offset.string())

  fun _array(h: TestHelper, text: String, from: USize, to: USize) ? =>
    let count = text.size() - from.max(to)
    let expected = Array[U8] .> append(text)
    for i in Range[USize].till(0, count) do
      expected(to + i)? = text(from + i)?
    end
    let context: String =
      text.size().string() + " from " + from.string() + " to " + to.string()

    let a = Array[U8] .> append(text)
    a.copy_to(a, from, to, count)
    h.assert_array_eq[U8](expected, a, "copy_to " + context)

    let b = Array[U8] .> append(text)
    b.copy_from(b, from, to, count)
    h.assert_array_eq[U8](expected, b, "copy_from " + context)

    // Elements that are larger than a byte.
    let expected' = Array[(U8, U64)]
    for c in expected.values() do expected'.push((c, c.u64())) end
    let d = Array[(U8, U64)]
    for c in text.values() do d.push((c, c.u64())) end
    d.copy_to(d, from, to, count)
    for (i, (x, y)) in expected'.pairs() do
      (let x', let y') = d(i)?
      if (x != x') or (y != y') then
        h.fail("copy_to of tuples, " + context + ", at " + i.string())
        return
      end
    end

class \nodoc\ iso _TestArrayCopyTo is UnitTest
  fun name(): String =>
      "builtin/Array.copy_to"

  fun apply(h: TestHelper) =>
    // Test that a using an uninitialized array as a source leaves the destination unchanged
    let src1: Array[U8] = []
    let dest1: Array[U8] = [0; 1; 2; 3; 4; 5; 6]
    src1.copy_to(dest1, 0, 0, 10)
    h.assert_array_eq[U8]([0; 1; 2; 3; 4; 5; 6], dest1)

    // Test that copying from an empty source array leaves
    // the destination unchanged
    let src2: Array[U8] = [1]
    let dest2: Array[U8] = [0; 1; 2; 3; 4; 5; 6]
    try src2.pop()? end
    src2.copy_to(dest2, 0, 0, 10)
    h.assert_eq[USize](0, src2.size())
    h.assert_array_eq[U8]([0; 1; 2; 3; 4; 5; 6], dest2)

    // try to copy 10 elements; some non-existant
    let src3: Array[U8] = [1]
    let dest3: Array[U8] = [0; 1; 2; 3; 4; 5; 6]
    src3.copy_to(dest3, 0, 0, 10)
    h.assert_array_eq[U8]([1; 1; 2; 3; 4; 5; 6], dest3)

    // try to copy from too high start index
    let src4: Array[U8] = [1]
    let dest4: Array[U8] = [0; 1; 2; 3; 4; 5; 6]
    src4.copy_to(dest4, 11, 0, 1)
    h.assert_array_eq[U8]([0; 1; 2; 3; 4; 5; 6], dest4)

    // copies the sole available element
    let src5: Array[U8] = [1]
    let dest5: Array[U8] = [0; 1; 2; 3; 4; 5; 6]
    src5.copy_to(dest5, 0, 0, 10)
    h.assert_array_eq[U8]([1; 1; 2; 3; 4; 5; 6], dest5)

    // copy larger than destination chunk into the middle of destination
    let src6: Array[U8] = [0; 1; 2; 3; 4; 5; 6]
    let dest6: Array[U8] = [7; 8; 9]
    src6.copy_to(dest6, 0, 1, 7)
    h.assert_array_eq[U8]([7; 0; 1; 2; 3; 4; 5; 6], dest6)

    // copy into the front of destination so copied amount fits within
    // existing destination
    let src7: Array[U8] = [0; 1]
    let dest7: Array[U8] = [4; 5; 6]
    src7.copy_to(dest7, 0, 0, 2)
    h.assert_array_eq[U8]([0; 1; 6], dest7)

    // copy into the middle of a destination
    let src8: Array[U8] = [0]
    let dest8: Array[U8] = [4; 5; 6]
    src8.copy_to(dest8, 0, 1, 1)
    h.assert_array_eq[U8]([4; 0; 6], dest8)

    // copy onto the end of the destination
    let src9: Array[U8] = [0]
    let dest9: Array[U8] = [4; 5; 6]
    src9.copy_to(dest9, 0, 2, 1)
    h.assert_array_eq[U8]([4; 5; 0], dest9)

    // destination is empty
    let src10: Array[U8] = [0; 1; 2; 3]
    let dest10: Array[U8] = []
    src10.copy_to(dest10, 0, 0, 4)
    h.assert_array_eq[U8]([0; 1; 2; 3], dest10)

    // copy right after the  end of the destination
    let src11: Array[U8] = [0]
    let dest11: Array[U8] = [4; 5; 6]
    src11.copy_to(dest11, 0, 3, 1)
    h.assert_array_eq[U8]([4; 5; 6; 0], dest11)

    // destination index is "someone else's memory"
    let src12: Array[U8] = [0]
    let dest12: Array[U8] = [4; 5; 6]
    src12.copy_to(dest12, 0, 100, 1)
    h.assert_array_eq[U8]([4; 5; 6], dest12)

    // len is zero — no-op
    let src13: Array[U8] = [1; 2; 3]
    let dest13: Array[U8] = [4; 5; 6]
    src13.copy_to(dest13, 0, 0, 0)
    h.assert_array_eq[U8]([4; 5; 6], dest13)

class \nodoc\ iso _TestArrayCopyOverflowBounds is UnitTest
  fun name(): String => "builtin/Array.copy_overflow_bounds"

  fun apply(h: TestHelper) =>
    let extreme = USize.max_value() - 1

    // copy_from: dst_idx that would wrap dst_idx + len to a small value
    let cf_src1: Array[U8] = [1; 2; 3]
    let cf_dst1: Array[U8] = [9; 8; 7]
    cf_dst1.copy_from(cf_src1, 0, extreme, 3)
    h.assert_array_eq[U8]([9; 8; 7], cf_dst1)

    // copy_from: dst_idx = USize.max_value(), len = 1
    let cf_src2: Array[U8] = [1]
    let cf_dst2: Array[U8] = [9; 8; 7]
    cf_dst2.copy_from(cf_src2, 0, USize.max_value(), 1)
    h.assert_array_eq[U8]([9; 8; 7], cf_dst2)

    // copy_from: src_idx + len would exceed source size
    let cf_src3: Array[U8] = [1; 2; 3]
    let cf_dst3: Array[U8] = []
    cf_dst3.copy_from(cf_src3, 2, 0, 100)
    h.assert_array_eq[U8]([3], cf_dst3)

    // copy_from: extreme src_idx
    let cf_src4: Array[U8] = [1; 2; 3]
    let cf_dst4: Array[U8] = [9; 8; 7]
    cf_dst4.copy_from(cf_src4, extreme, 0, 1)
    h.assert_array_eq[U8]([9; 8; 7], cf_dst4)

    // copy_to: append one element at dst boundary
    let ct_src1: Array[U8] = [1; 2; 3]
    let ct_dst1: Array[U8] = [9; 8; 7]
    ct_src1.copy_to(ct_dst1, 0, 3, 1)
    h.assert_array_eq[U8]([9; 8; 7; 1], ct_dst1)

    // copy_to: dst_idx past dst size — no-op
    let ct_src2: Array[U8] = [1; 2; 3]
    let ct_dst2: Array[U8] = [9; 8; 7]
    ct_src2.copy_to(ct_dst2, 0, 100, 1)
    h.assert_array_eq[U8]([9; 8; 7], ct_dst2)

class \nodoc\ iso _TestArrayAppendConcatOverflowBounds is UnitTest
  fun name(): String => "builtin/Array.append_concat_overflow_bounds"

  fun apply(h: TestHelper) ? =>
    // concat: _size + len wraps when len is near USize.max_value()
    var a: Array[USize] = [1; 2; 3]
    let b: Array[USize] = [4; 5]
    a.concat(b.values() where len = USize.max_value() - 1)
    h.assert_array_eq[USize]([1; 2; 3], a)

    // concat: _size + len wraps to exactly 0
    a = [1; 2; 3]
    a.concat(b.values() where len = USize.max_value() - 2)
    h.assert_array_eq[USize]([1; 2; 3], a)

    // concat: legitimate len still works
    a = [1; 2; 3]
    a.concat(b.values() where len = 2)
    h.assert_eq[USize](5, a.size())
    h.assert_eq[USize](4, a(3)?)
    h.assert_eq[USize](5, a(4)?)

    // append: large len is clamped to source size, so the overflow
    // guard fires only when _size is near USize.max_value(). We can't
    // construct such an array, but we verify the normal path is intact.
    a = [1; 2; 3]
    a.append(b)
    h.assert_eq[USize](5, a.size())
    h.assert_eq[USize](4, a(3)?)
    h.assert_eq[USize](5, a(4)?)

class \nodoc\ iso _TestArrayMultiByteOverflowBounds is UnitTest
  fun name(): String => "builtin/Array.multibyte_overflow_bounds"

  fun apply(h: TestHelper) ? =>
    let arr: Array[U8] = [0; 1; 2; 3; 4; 5; 6; 7
      8; 9; 10; 11; 12; 13; 14; 15]
    let extreme = USize.max_value() - 1

    // Valid boundary reads succeed
    arr.read_u16(14)?
    arr.read_u32(12)?
    arr.read_u64(8)?
    arr.read_u128(0)?

    // One past boundary raises error
    h.assert_error({()(arr) ? => arr.read_u16(15)? })
    h.assert_error({()(arr) ? => arr.read_u32(13)? })
    h.assert_error({()(arr) ? => arr.read_u64(9)? })
    h.assert_error({()(arr) ? => arr.read_u128(1)? })

    // Extreme offset that would wrap the old addition-based check
    h.assert_error({()(arr) ? => arr.read_u16(extreme)? })
    h.assert_error({()(arr) ? => arr.read_u32(extreme)? })
    h.assert_error({()(arr) ? => arr.read_u64(extreme)? })
    h.assert_error({()(arr) ? => arr.read_u128(extreme)? })

    // Valid boundary updates succeed
    var marr: Array[U8] = [0; 1; 2; 3; 4; 5; 6; 7
      8; 9; 10; 11; 12; 13; 14; 15]
    marr.update_u16(14, 0)?
    marr.update_u32(12, 0)?
    marr.update_u64(8, 0)?
    marr.update_u128(0, 0)?

    // One past boundary raises error
    h.assert_error({()? =>
      let a: Array[U8] = [as U8: 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0]
      a.update_u16(15, 0)?
    })
    h.assert_error({()? =>
      let a: Array[U8] = [as U8: 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0]
      a.update_u32(13, 0)?
    })
    h.assert_error({()? =>
      let a: Array[U8] = [as U8: 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0]
      a.update_u64(9, 0)?
    })
    h.assert_error({()? =>
      let a: Array[U8] = [as U8: 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0]
      a.update_u128(1, 0)?
    })

    // Extreme offset that would wrap the old addition-based check
    h.assert_error({()? =>
      let a: Array[U8] = [as U8: 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0]
      a.update_u16(USize.max_value() - 1, 0)?
    })
    h.assert_error({()? =>
      let a: Array[U8] = [as U8: 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0]
      a.update_u32(USize.max_value() - 1, 0)?
    })
    h.assert_error({()? =>
      let a: Array[U8] = [as U8: 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0]
      a.update_u64(USize.max_value() - 1, 0)?
    })
    h.assert_error({()? =>
      let a: Array[U8] = [as U8: 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0; 0]
      a.update_u128(USize.max_value() - 1, 0)?
    })

class \nodoc\ iso _TestMath128 is UnitTest
  """
  Test 128 bit integer math.
  """
  fun name(): String => "builtin/Math128"

  fun apply(h: TestHelper) =>
    h.assert_eq[F64](0, U128(0).f64())
    h.assert_eq[F64](1, U128(1).f64())
    h.assert_eq[F64](1e10, U128(10_000_000_000).f64())
    h.assert_eq[F64](1e20, U128(100_000_000_000_000_000_000).f64())

    h.assert_eq[F64](0, I128(0).f64())
    h.assert_eq[F64](1, I128(1).f64())
    h.assert_eq[F64](1e10, I128(10_000_000_000).f64())
    h.assert_eq[F64](1e20, I128(100_000_000_000_000_000_000).f64())

    h.assert_eq[F64](-1, I128(-1).f64())
    h.assert_eq[F64](-1e10, I128(-10_000_000_000).f64())
    h.assert_eq[F64](-1e20, I128(-100_000_000_000_000_000_000).f64())

    h.assert_eq[I128](0, 0 * 3)
    h.assert_eq[I128](8, 2 * 4)
    h.assert_eq[I128](1_000_000_000_000, 1_000_000 * 1_000_000)
    h.assert_eq[I128](100_000_000_000_000_000_000,
      10_000_000_000 * 10_000_000_000)

    h.assert_eq[I128](-8, -2 * 4)
    h.assert_eq[I128](-1_000_000_000_000, -1_000_000 * 1_000_000)
    h.assert_eq[I128](-100_000_000_000_000_000_000,
      -10_000_000_000 * 10_000_000_000)

    h.assert_eq[I128](8, -2 * -4)
    h.assert_eq[I128](1_000_000_000_000, -1_000_000 * -1_000_000)
    h.assert_eq[I128](100_000_000_000_000_000_000,
      -10_000_000_000 * -10_000_000_000)

    // Stop compiler moaning about dividing by constant 0.
    var uzero = U128(0)
    var izero = I128(0)

    // division
    h.assert_eq[U128](0, 100 / uzero)
    h.assert_eq[U128](2, 8 / 4)
    h.assert_eq[U128](1_000_000, 1_000_000_000_000 / 1_000_000)
    h.assert_eq[U128](10_000_000_000,
      100_000_000_000_000_000_000 / 10_000_000_000)

    h.assert_eq[I128](0, 100 / izero)
    h.assert_eq[I128](2, 8 / 4)
    h.assert_eq[I128](1_000_000, 1_000_000_000_000 / 1_000_000)
    h.assert_eq[I128](10_000_000_000,
      100_000_000_000_000_000_000 / 10_000_000_000)

    h.assert_eq[I128](0, -100 / izero)
    h.assert_eq[I128](-2, -8 / 4)
    h.assert_eq[I128](-1_000_000, -1_000_000_000_000 / 1_000_000)
    h.assert_eq[I128](-10_000_000_000,
      -100_000_000_000_000_000_000 / 10_000_000_000)

    h.assert_eq[I128](0, -100 / -izero)
    h.assert_eq[I128](2, -8 / -4)
    h.assert_eq[I128](1_000_000, -1_000_000_000_000 / -1_000_000)
    h.assert_eq[I128](10_000_000_000,
      -100_000_000_000_000_000_000 / -10_000_000_000)

    // remainder
    h.assert_eq[U128](0, 100 % uzero)
    h.assert_eq[U128](5, 13 % 8)
    h.assert_eq[U128](28, 40_000_000_028 % 10_000_000_000)

    h.assert_eq[I128](0, 100 % izero)
    h.assert_eq[I128](5, 13 % 8)
    h.assert_eq[I128](28, 40_000_000_028 % 10_000_000_000)

    h.assert_eq[I128](-5, -13 % 8)
    h.assert_eq[I128](-28, -40_000_000_028 % 10_000_000_000)

    h.assert_eq[I128](5, 13 % -8)
    h.assert_eq[I128](28, 40_000_000_028 % -10_000_000_000)

    h.assert_eq[I128](-5, -13 % -8)
    h.assert_eq[I128](-28, -40_000_000_028 % -10_000_000_000)

    // floored division
    h.assert_eq[U128](0, U128(100).fld(uzero))
    h.assert_eq[U128](2, U128(8).fld(4))
    h.assert_eq[U128](1_000_000, U128(1_000_000_000_000).fld(1_000_000))
    h.assert_eq[U128](10_000_000_000,
      U128(100_000_000_000_000_000_000).fld(10_000_000_000))

    h.assert_eq[I128](0, I128(100).fld(izero))
    h.assert_eq[I128](2, I128(8).fld(4))
    h.assert_eq[I128](1_000_000, I128(1_000_000_000_000).fld(1_000_000))
    h.assert_eq[I128](10_000_000_000,
      I128(100_000_000_000_000_000_000).fld(10_000_000_000))

    h.assert_eq[I128](0, I128(-100).fld(izero))
    h.assert_eq[I128](-2, I128(-8).fld(4))
    h.assert_eq[I128](-1_000_000, I128(-1_000_000_000_000).fld(1_000_000))
    h.assert_eq[I128](-10_000_000_000,
      I128(-100_000_000_000_000_000_000).fld(10_000_000_000))

    h.assert_eq[I128](0, I128(-100).fld(-izero))
    h.assert_eq[I128](2, I128(-8).fld(-4))
    h.assert_eq[I128](1_000_000, I128(-1_000_000_000_000).fld(-1_000_000))
    h.assert_eq[I128](10_000_000_000,
      I128(-100_000_000_000_000_000_000).fld(-10_000_000_000))

    // modulo
    h.assert_eq[U128](0, U128(100) %% uzero)
    h.assert_eq[U128](5, U128(13) %% 8)
    h.assert_eq[U128](28, U128(40_000_000_028) %% 10_000_000_000)

    h.assert_eq[I128](0, I128(100) %% izero)
    h.assert_eq[I128](5, I128(13) %% 8)
    h.assert_eq[I128](28, I128(40_000_000_028) %% 10_000_000_000)

    h.assert_eq[I128](3, I128(-13) %% 8)
    h.assert_eq[I128](9999999972, I128(-40_000_000_028) %% 10_000_000_000)

    h.assert_eq[I128](-3, I128(13) %% -8)
    h.assert_eq[I128](-9999999972, I128(40_000_000_028) %% -10_000_000_000)

    h.assert_eq[I128](-5, I128(-13) %% -8)
    h.assert_eq[I128](-28, I128(-40_000_000_028) %% -10_000_000_000)

class \nodoc\ iso _TestDivrem is UnitTest
  fun name(): String => "builtin/Divrem"

  fun test_divrem_signed[T: (Integer[T] val & Signed)](
    h: TestHelper,
    type_name: String)
  =>
    (let q1, let r1) = T(11).divrem(T(3))
    h.assert_eq[T](3, q1, "[" + type_name + "] 11 divrem 3 quotient")
    h.assert_eq[T](2, r1, "[" + type_name + "] 11 divrem 3 remainder")

    (let q2, let r2) = T(-10).divrem(T(3))
    h.assert_eq[T](-3, q2, "[" + type_name + "] -10 divrem 3 quotient")
    h.assert_eq[T](-1, r2, "[" + type_name + "] -10 divrem 3 remainder")

    // divrem_unsafe
    (let q3, let r3) = T(11).divrem_unsafe(T(3))
    h.assert_eq[T](3, q3, "[" + type_name + "] 11 divrem_unsafe 3 quotient")
    h.assert_eq[T](2, r3, "[" + type_name + "] 11 divrem_unsafe 3 remainder")

    (let q4, let r4) = T(-10).divrem_unsafe(T(3))
    h.assert_eq[T](-3, q4,
      "[" + type_name + "] -10 divrem_unsafe 3 quotient")
    h.assert_eq[T](-1, r4,
      "[" + type_name + "] -10 divrem_unsafe 3 remainder")

  fun test_divrem_unsigned[T: (Integer[T] val & Unsigned)](
    h: TestHelper,
    type_name: String)
  =>
    (let q1, let r1) = T(11).divrem(T(3))
    h.assert_eq[T](3, q1, "[" + type_name + "] 11 divrem 3 quotient")
    h.assert_eq[T](2, r1, "[" + type_name + "] 11 divrem 3 remainder")

    // divrem_unsafe
    (let q2, let r2) = T(11).divrem_unsafe(T(3))
    h.assert_eq[T](3, q2,
      "[" + type_name + "] 11 divrem_unsafe 3 quotient")
    h.assert_eq[T](2, r2,
      "[" + type_name + "] 11 divrem_unsafe 3 remainder")

  fun apply(h: TestHelper) =>
    test_divrem_signed[I8](h, "I8")
    test_divrem_signed[I16](h, "I16")
    test_divrem_signed[I32](h, "I32")
    test_divrem_signed[I64](h, "I64")
    test_divrem_signed[ILong](h, "ILong")
    test_divrem_signed[ISize](h, "ISize")
    test_divrem_signed[I128](h, "I128")

    test_divrem_unsigned[U8](h, "U8")
    test_divrem_unsigned[U16](h, "U16")
    test_divrem_unsigned[U32](h, "U32")
    test_divrem_unsigned[U64](h, "U64")
    test_divrem_unsigned[ULong](h, "ULong")
    test_divrem_unsigned[USize](h, "USize")
    test_divrem_unsigned[U128](h, "U128")

class \nodoc\ iso _TestDiv is UnitTest
  fun name(): String => "builtin/Div"

  fun test_div_signed[T: (Integer[T] val & Signed)](h: TestHelper) =>
    h.assert_eq[T](0, T(13) / T(0))
    h.assert_eq[T](T.min_value(), T.min_value() / -1)
    h.assert_eq[T](2, T(8) / 4)
    h.assert_eq[T](-2, T(-8) / 4)
    h.assert_eq[T](-2, T(8) / -4)
    h.assert_eq[T](2, T(-8) / -4)

    // Variables prevent compile-time constant folding, exercising the
    // runtime division path.
    var neg_one = T.from[I8](-1)
    var min_val = T.min_value()
    h.assert_eq[T](T.min_value(), min_val / neg_one)
    h.assert_eq[T](0, min_val % neg_one)

  fun test_div_unsigned[T: (Integer[T] val & Unsigned)](h: TestHelper) =>
    h.assert_eq[T](0, T(13) / T(0))
    h.assert_eq[T](2, T(8) / 4)

  fun test_div_unsafe_signed[T: (Integer[T] val & Signed)](
    h: TestHelper,
    type_name: String)
  =>
    h.assert_eq[T](2, T(8).div_unsafe(4),
      "[" + type_name + "] 8 div_unsafe 4")
    h.assert_eq[T](-2, T(-8).div_unsafe(4),
      "[" + type_name + "] -8 div_unsafe 4")
    h.assert_eq[T](-2, T(8).div_unsafe(-4),
      "[" + type_name + "] 8 div_unsafe -4")
    h.assert_eq[T](2, T(-8).div_unsafe(-4),
      "[" + type_name + "] -8 div_unsafe -4")

  fun test_div_unsafe_unsigned[T: (Integer[T] val & Unsigned)](
    h: TestHelper,
    type_name: String)
  =>
    h.assert_eq[T](2, T(8).div_unsafe(4),
      "[" + type_name + "] 8 div_unsafe 4")

  fun apply(h: TestHelper) =>
    test_div_signed[I8](h)
    test_div_signed[I16](h)
    test_div_signed[I32](h)
    test_div_signed[I64](h)
    test_div_signed[ILong](h)
    test_div_signed[ISize](h)
    test_div_signed[I128](h)

    test_div_unsigned[U8](h)
    test_div_unsigned[U16](h)
    test_div_unsigned[U32](h)
    test_div_unsigned[U64](h)
    test_div_unsigned[ULong](h)
    test_div_unsigned[USize](h)
    test_div_unsigned[U128](h)

    test_div_unsafe_signed[I8](h, "I8")
    test_div_unsafe_signed[I16](h, "I16")
    test_div_unsafe_signed[I32](h, "I32")
    test_div_unsafe_signed[I64](h, "I64")
    test_div_unsafe_signed[ILong](h, "ILong")
    test_div_unsafe_signed[ISize](h, "ISize")
    test_div_unsafe_signed[I128](h, "I128")

    test_div_unsafe_unsigned[U8](h, "U8")
    test_div_unsafe_unsigned[U16](h, "U16")
    test_div_unsafe_unsigned[U32](h, "U32")
    test_div_unsafe_unsigned[U64](h, "U64")
    test_div_unsafe_unsigned[ULong](h, "ULong")
    test_div_unsafe_unsigned[USize](h, "USize")
    test_div_unsafe_unsigned[U128](h, "U128")

class \nodoc\ iso _TestRem is UnitTest
  """
  Test rem on various bit widths.
  """
  fun name(): String => "builtin/Rem"

  fun test_rem_signed[T: (Integer[T] val & Signed)](h: TestHelper) =>
    // special cases
    h.assert_eq[T](0, T(13) % T(0))
    h.assert_eq[T](0, T.min_value() % -1)

    h.assert_eq[T](5, T(13) % 8)
    h.assert_eq[T](-5, T(-13) % 8)
    h.assert_eq[T](5, T(13) % -8)
    h.assert_eq[T](-5, T(-13) % -8)

  fun test_rem_unsigned[T: (Integer[T] val & Unsigned)](h: TestHelper) =>
    h.assert_eq[T](0, T(13) % T(0))
    h.assert_eq[T](5, T(13) % 8)

  fun test_rem_unsafe_signed[T: (Integer[T] val & Signed)](
    h: TestHelper,
    type_name: String)
  =>
    h.assert_eq[T](5, T(13).rem_unsafe(8),
      "[" + type_name + "] 13 rem_unsafe 8")
    h.assert_eq[T](-5, T(-13).rem_unsafe(8),
      "[" + type_name + "] -13 rem_unsafe 8")
    h.assert_eq[T](5, T(13).rem_unsafe(-8),
      "[" + type_name + "] 13 rem_unsafe -8")
    h.assert_eq[T](-5, T(-13).rem_unsafe(-8),
      "[" + type_name + "] -13 rem_unsafe -8")

  fun test_rem_unsafe_unsigned[T: (Integer[T] val & Unsigned)](
    h: TestHelper,
    type_name: String)
  =>
    h.assert_eq[T](5, T(13).rem_unsafe(8),
      "[" + type_name + "] 13 rem_unsafe 8")

  fun apply(h: TestHelper) =>
    test_rem_signed[I8](h)
    test_rem_signed[I16](h)
    test_rem_signed[I32](h)
    test_rem_signed[I64](h)
    test_rem_signed[ISize](h)
    test_rem_signed[ILong](h)
    test_rem_signed[I128](h)

    test_rem_unsigned[U8](h)
    test_rem_unsigned[U16](h)
    test_rem_unsigned[U32](h)
    test_rem_unsigned[U64](h)
    test_rem_unsigned[USize](h)
    test_rem_unsigned[ULong](h)
    test_rem_unsigned[U128](h)

    test_rem_unsafe_signed[I8](h, "I8")
    test_rem_unsafe_signed[I16](h, "I16")
    test_rem_unsafe_signed[I32](h, "I32")
    test_rem_unsafe_signed[I64](h, "I64")
    test_rem_unsafe_signed[ISize](h, "ISize")
    test_rem_unsafe_signed[ILong](h, "ILong")
    test_rem_unsafe_signed[I128](h, "I128")

    test_rem_unsafe_unsigned[U8](h, "U8")
    test_rem_unsafe_unsigned[U16](h, "U16")
    test_rem_unsafe_unsigned[U32](h, "U32")
    test_rem_unsafe_unsigned[U64](h, "U64")
    test_rem_unsafe_unsigned[USize](h, "USize")
    test_rem_unsafe_unsigned[ULong](h, "ULong")
    test_rem_unsafe_unsigned[U128](h, "U128")

class \nodoc\ iso _TestFld is UnitTest
  fun name(): String => "builtin/Fld"

  fun test_fld_signed[T: (Integer[T] val & Signed)](h: TestHelper, type_name: String) =>
    h.assert_eq[T](0, T(11).fld(T(0)), "[" + type_name + "] 11 fld 0")
    h.assert_eq[T](0, T(-11).fld(T(0)), "[" + type_name + "] -11 fld 0")
    h.assert_eq[T](0, T(0).fld(T(11)), "[" + type_name + "] 0 fld 11")
    h.assert_eq[T](0, T(0).fld(T(-11)), "[" + type_name + "] 0 fld -11")
    h.assert_eq[T](T.min_value(), T.min_value().fld(T(-1)), "[" + type_name + "] MIN fld -1")

    h.assert_eq[T](-2, T(-12).fld(T(8)), "[" + type_name + "] -12 fld 8")
    h.assert_eq[T](-2, T(12).fld(T(-8)), "[" + type_name + "] 12 fld -8")
    h.assert_eq[T](1, T(12).fld(T(8)), "[" + type_name + "] 12 fld 8")

    // fld_unsafe
    h.assert_eq[T](1, T(13).fld_unsafe(T(8)), "[" + type_name + "] 13 fld_unsafe 8")
    h.assert_eq[T](-2, T(-13).fld_unsafe(T(8)), "[" + type_name + "] -13 fld_unsafe 8")
    h.assert_eq[T](-2, T(13).fld_unsafe(T(-8)), "[" + type_name + "] 13 fld_unsafe -8")
    h.assert_eq[T](1, T(-13).fld_unsafe(T(-8)), "[" + type_name + "] -13 fld_unsafe 8")

  fun test_fld_unsigned[T: (Integer[T] val & Unsigned)](h: TestHelper, type_name: String) =>
    h.assert_eq[T](0, T(11).fld(T(0)), "[" + type_name + "] 11 fld 0")
    h.assert_eq[T](0, T(0).fld(T(11)), "[" + type_name + "] 0 fld 11")

    h.assert_eq[T](1, T(12).fld(T(8)), "[" + type_name + "] 12 fld 8")

    // fld_unsafe
    h.assert_eq[T](1, T(13).fld_unsafe(T(8)), "[" + type_name + "] 13 fld_unsafe 8")

  fun apply(h: TestHelper) =>
    test_fld_signed[I8](h, "I8")
    test_fld_signed[I16](h, "I16")
    test_fld_signed[I32](h, "I32")
    test_fld_signed[I64](h, "I64")
    test_fld_signed[ILong](h, "ILong")
    test_fld_signed[ISize](h, "ISize")
    test_fld_signed[I128](h, "I128")

    test_fld_unsigned[U8](h, "U8")
    test_fld_unsigned[U16](h, "U16")
    test_fld_unsigned[U32](h, "U32")
    test_fld_unsigned[U64](h, "U64")
    test_fld_unsigned[ULong](h, "ULong")
    test_fld_unsigned[USize](h, "USize")
    test_fld_unsigned[U128](h, "U128")

class \nodoc\ iso _TestMod is UnitTest
  fun name(): String => "builtin/Mod"

  fun test_mod_signed[T: (Integer[T] val & Signed)](h: TestHelper, type_name: String) =>
    // mod
    // special cases
    h.assert_eq[T](0, T(13) %% T(0), "[" + type_name + "] 13 %% 0")
    h.assert_eq[T](0, T(-13) %% T(0), "[" + type_name + "] -13 %% 0")
    h.assert_eq[T](0, T(0) %% T(-13), "[" + type_name + "] 0 %% -13")
    h.assert_eq[T](0, T.min_value() %% -1, "[" + type_name + "] MIN %% -1")

    h.assert_eq[T](5, T(13) %% 8, "[" + type_name + "] 13 %% 8")
    h.assert_eq[T](3, T(-13) %% 8, "[" + type_name + "] -13 %% 8")
    h.assert_eq[T](-3, T(13) %% -8, "[" + type_name + "] 13 %% -8")
    h.assert_eq[T](-5, T(-13) %% -8, "[" + type_name + "] -13 %% -8")

    var one = T(1)
    var two = T(2)
    var neg_one = T(-1)
    var min_val = T.min_value()
    h.assert_eq[T](T.min_value() + 1, one.mod(min_val),
      "[" + type_name + "] 1 mod MIN")
    h.assert_eq[T](T.min_value() + 2, two.mod(min_val),
      "[" + type_name + "] 2 mod MIN")
    h.assert_eq[T](0, min_val.mod(min_val),
      "[" + type_name + "] MIN mod MIN")
    h.assert_eq[T](neg_one, neg_one.mod(min_val),
      "[" + type_name + "] -1 mod MIN")
    h.assert_eq[T](0, T(0).mod(min_val),
      "[" + type_name + "] 0 mod MIN")
    h.assert_eq[T](-1, T.max_value().mod(min_val),
      "[" + type_name + "] MAX mod MIN")

    // modc
    h.assert_eq[T](T.min_value() + 1, one.modc(min_val)._1,
      "[" + type_name + "] 1 modc MIN result")
    h.assert_eq[Bool](false, one.modc(min_val)._2,
      "[" + type_name + "] 1 modc MIN overflow flag")

    // mod_partial
    h.assert_eq[T](T.min_value() + 1,
      try one.mod_partial(min_val)? else T(0) end,
      "[" + type_name + "] 1 mod_partial MIN")

    // mod_unsafe
    h.assert_eq[T](5, T(13) %%~ 8, "[" + type_name + "] 13 %%~ 8")
    h.assert_eq[T](3, T(-13) %%~ 8, "[" + type_name + "] -13 %%~ 8")
    h.assert_eq[T](-3, T(13) %%~ -8, "[" + type_name + "] 13 %%~ -8")
    h.assert_eq[T](-5, T(-13) %%~ -8, "[" + type_name + "] -13 %%~ -8")
    h.assert_eq[T](0, T(16) %%~ 8, "[" + type_name + "] 16 %%~ 8")
    h.assert_eq[T](0, T(-16) %%~ 8, "[" + type_name + "] -16 %%~ 8")
    h.assert_eq[T](0, T(16) %%~ -8, "[" + type_name + "] 16 %%~ -8")
    h.assert_eq[T](0, T(0) %%~ -8, "[" + type_name + "] 0 %%~ -8")
    h.assert_eq[T](T.min_value() + 1, one.mod_unsafe(min_val),
      "[" + type_name + "] 1 mod_unsafe MIN")
    h.assert_eq[T](T.min_value() + 2, two.mod_unsafe(min_val),
      "[" + type_name + "] 2 mod_unsafe MIN")
    h.assert_eq[T](-1, T.max_value().mod_unsafe(min_val),
      "[" + type_name + "] MAX mod_unsafe MIN")
    h.assert_eq[T](0, min_val.mod_unsafe(min_val),
      "[" + type_name + "] MIN mod_unsafe MIN")
    h.assert_eq[T](neg_one, neg_one.mod_unsafe(min_val),
      "[" + type_name + "] -1 mod_unsafe MIN")
    h.assert_eq[T](0, T(0).mod_unsafe(min_val),
      "[" + type_name + "] 0 mod_unsafe MIN")
    h.assert_eq[T](T.max_value() - 1, neg_one.mod_unsafe(T.max_value()),
      "[" + type_name + "] -1 mod_unsafe MAX")
    h.assert_eq[T](T.max_value() - 1, min_val.mod_unsafe(T.max_value()),
      "[" + type_name + "] MIN mod_unsafe MAX")

  fun test_mod_unsigned[T: (Integer[T] val & Unsigned)](h: TestHelper, type_name: String) =>
    h.assert_eq[T](0, T(13) %% T(0), "[" + type_name + "] 13 %% 0")
    h.assert_eq[T](0, T(0) %% T(13), "[" + type_name + "] 0 %% 13")
    h.assert_eq[T](5, T(13) %% T(8), "[" + type_name + "] 13 %% 8")

    // mod_unsafe
    h.assert_eq[T](5, T(13) %%~ 8, "[" + type_name + "] 13 %%~ 8")

  fun test_mod_float[T: (FloatingPoint[T] val & Float)](h: TestHelper, type_name: String) ? =>
    let inf = T.from[F64]("Inf".f64()?)
    let minf = T.from[F64]("-Inf".f64()?)
    let nan = T.from[F64]("NaN".f64()?)

    // special cases - 0
    h.assert_true((T(1.5) %% T(0.0)).nan(), "[" + type_name + "] 1.5 %% 0.0")
    h.assert_true((T(-1.5) %% T(0.0)).nan(), "[" + type_name + "] -1.5 %% 0.0")
    h.assert_eq[T](T(0.0), T(0.0) %% T(1.5), "[" + type_name + "] 0.0 %% 1.5")

    // with nan
    h.assert_true((nan %% T(1.5)).nan(), "[" + type_name + "] NaN %% 1.5")
    h.assert_true((T(1.5) %% nan).nan(), "[" + type_name + "] 1.5 %% NaN")

    // with inf
    h.assert_true((inf %% T(1.5)).nan(), "[" + type_name + "] inf %% 1.5")
    h.assert_true((inf %% T(-1.5)).nan(), "[" + type_name + "] inf %% -1.5")
    h.assert_eq[T](T(1.5), T(1.5) %% inf, "[" + type_name + "] 1.5 %% inf")
    h.assert_true((minf %% T(1.5)).nan(), "[" + type_name + "] -inf %% 1.5")
    h.assert_true((minf %% T(-1.5)).nan(), "[" + type_name + "] -inf %% -1.5")
    h.assert_true((T(1.5) %% minf).infinite(), "[" + type_name + "] 1.5 %% -inf")

    h.assert_eq[T](T(7.0), T(15.0) %% T(8.0), "[" + type_name + "] 15.0 %% 8.0")
    h.assert_eq[T](T(1.0), T(-15.0) %% T(8.0), "[" + type_name + "] -15.0 %% 8.0")
    h.assert_eq[T](T(-1.0), T(15.0) %% T(-8.0), "[" + type_name + "] 15.0 %% -8.0")
    h.assert_eq[T](T(-7.0), T(-15.0) %% T(-8.0), "[" + type_name + "] -15.0 %% -8.0")

    // mod_unsafe
    h.assert_eq[T](T(7.0), T(15.0) %%~ T(8.0), "[" + type_name + "] 15.0 %%~ 8.0")
    h.assert_eq[T](T(1.0), T(-15.0) %%~ T(8.0), "[" + type_name + "] -15.0 %%~ 8.0")
    h.assert_eq[T](T(-1.0), T(15.0) %%~ T(-8.0), "[" + type_name + "] 15.0 %%~ -8.0")
    h.assert_eq[T](T(-7.0), T(-15.0) %%~ T(-8.0), "[" + type_name + "] -15.0 %%~ -8.0")

  fun apply(h: TestHelper) ? =>
    test_mod_signed[I8](h, "I8")
    test_mod_signed[I16](h, "I16")
    test_mod_signed[I32](h, "I32")
    test_mod_signed[I64](h, "I64")
    test_mod_signed[ISize](h, "ISize")
    test_mod_signed[ILong](h, "ILong")
    test_mod_signed[I128](h, "I128")

    test_mod_unsigned[U8](h, "U8")
    test_mod_unsigned[U16](h, "U16")
    test_mod_unsigned[U32](h, "U32")
    test_mod_unsigned[USize](h, "USize")
    test_mod_unsigned[ULong](h, "ULong")
    test_mod_unsigned[U128](h, "U128")

    test_mod_float[F32](h, "F32")?
    test_mod_float[F64](h, "F64")?

trait \nodoc\ iso SafeArithmeticTest is UnitTest
  fun test[A: (Equatable[A] #read & Stringable #read)](
    h: TestHelper,
    expected: (A, Bool),
    actual: (A, Bool),
    loc: SourceLoc = __loc)
  =>
    h.assert_eq[A](expected._1, actual._1 where loc=loc)
    h.assert_eq[Bool](expected._2, actual._2 where loc=loc)

  fun test_overflow[A: (Equatable[A] #read & Stringable #read)](
    h: TestHelper,
    actual: (A, Bool),
    loc: SourceLoc = __loc)
  =>
    h.assert_eq[Bool](true, actual._2)

class \nodoc\ iso _TestAddc is SafeArithmeticTest
  """
  Test addc on various bit widths.
  """
  fun name(): String => "builtin/Addc"

  fun apply(h: TestHelper) =>
    test[U8](h, (0xff, false), U8(0xfe).addc(1))
    test[U8](h, (0, true), U8(0xff).addc(1))
    test[U8](h, (0xfe, true), U8(0xff).addc(0xff))

    test[U16](h, (0xffff, false), U16(0xfffe).addc(1))
    test[U16](h, (0, true), U16(0xffff).addc(1))
    test[U16](h, (0xfffe, true), U16(0xffff).addc(0xffff))

    test[U32](h, (0xffff_ffff, false), U32(0xffff_fffe).addc(1))
    test[U32](h, (0, true), U32(0xffff_ffff).addc(1))
    test[U32](h, (0xffff_fffe, true), U32(0xffff_ffff).addc(0xffff_ffff))

    test[U64](h, (0xffff_ffff_ffff_ffff, false),
      U64(0xffff_ffff_ffff_fffe).addc(1))
    test[U64](h, (0, true),
      U64(0xffff_ffff_ffff_ffff).addc(1))
    test[U64](h, (0xffff_ffff_ffff_fffe, true),
      U64(0xffff_ffff_ffff_ffff).addc(0xffff_ffff_ffff_ffff))

    test[U128](h, (0xffff_ffff_ffff_ffff_ffff_ffff_ffff_ffff, false),
      U128(0xffff_ffff_ffff_ffff_ffff_ffff_ffff_fffe).addc(1))
    test[U128](h, (0, true),
      U128(0xffff_ffff_ffff_ffff_ffff_ffff_ffff_ffff).addc(1))
    test[U128](h, (0xffff_ffff_ffff_ffff_ffff_ffff_ffff_fffe, true),
      U128(0xffff_ffff_ffff_ffff_ffff_ffff_ffff_ffff).addc(0xffff_ffff_ffff_ffff_ffff_ffff_ffff_ffff))

    test[I8](h, (0x7f, false), I8( 0x7e).addc( 1))
    test[I8](h, (-0x80, false), I8(-0x7f).addc(-1))
    test[I8](h, (-0x80, true), I8( 0x7f).addc( 1))
    test[I8](h, (0x7f, true), I8(-0x80).addc(-1))

    test[I16](h, (0x7fff, false), I16( 0x7ffe).addc( 1))
    test[I16](h, (-0x8000, false), I16(-0x7fff).addc(-1))
    test[I16](h, (-0x8000, true), I16( 0x7fff).addc( 1))
    test[I16](h, (0x7fff, true), I16(-0x8000).addc(-1))

    test[I32](h, (0x7fff_ffff, false), I32( 0x7fff_fffe).addc( 1))
    test[I32](h, (-0x8000_0000, false), I32(-0x7fff_ffff).addc(-1))
    test[I32](h, (-0x8000_0000, true), I32( 0x7fff_ffff).addc( 1))
    test[I32](h, (0x7fff_ffff, true), I32(-0x8000_0000).addc(-1))

    test[I64](h, (0x7fff_ffff_ffff_ffff, false),
      I64( 0x7fff_ffff_ffff_fffe).addc( 1))
    test[I64](h, (-0x8000_0000_0000_0000, false),
      I64(-0x7fff_ffff_ffff_ffff).addc(-1))
    test[I64](h, (-0x8000_0000_0000_0000, true),
      I64( 0x7fff_ffff_ffff_ffff).addc( 1))
    test[I64](h, (0x7fff_ffff_ffff_ffff, true),
      I64(-0x8000_0000_0000_0000).addc(-1))

    test[I128](h, (0x7fff_ffff_ffff_ffff_ffff_ffff_ffff_ffff, false),
      I128( 0x7fff_ffff_ffff_ffff_ffff_ffff_ffff_fffe).addc( 1))
    test[I128](h, (-0x8000_0000_0000_0000_0000_0000_0000_0000, false),
      I128(-0x7fff_ffff_ffff_ffff_ffff_ffff_ffff_ffff).addc(-1))
    test[I128](h, (-0x8000_0000_0000_0000_0000_0000_0000_0000, true),
      I128( 0x7fff_ffff_ffff_ffff_ffff_ffff_ffff_ffff).addc( 1))
    test[I128](h, (0x7fff_ffff_ffff_ffff_ffff_ffff_ffff_ffff, true),
      I128(-0x8000_0000_0000_0000_0000_0000_0000_0000).addc(-1))

class \nodoc\ iso _TestSubc is SafeArithmeticTest
  """
  Test addc on various bit widths.
  """
  fun name(): String => "builtin/Subc"

  fun apply(h: TestHelper) =>
    test[U8](h, (0, false), U8(1).subc(1))
    test[U8](h, (0xff, true), U8(0).subc(1))
    test[U8](h, (1, true), U8(0).subc(0xff))

    test[U16](h, (0, false), U16(1).subc(1))
    test[U16](h, (0xffff, true), U16(0).subc(1))
    test[U16](h, (1, true), U16(0).subc(0xffff))

    test[U32](h, (0, false), U32(1).subc(1))
    test[U32](h, (0xffff_ffff, true), U32(0).subc(1))
    test[U32](h, (1, true), U32(0).subc(0xffff_ffff))

    test[U64](h, (0, false), U64(1).subc(1))
    test[U64](h, (0xffff_ffff_ffff_ffff, true), U64(0).subc(1))
    test[U64](h, (1, true), U64(0).subc(0xffff_ffff_ffff_ffff))

    test[U128](h, (0, false), U128(1).subc(1))
    test[U128](h, (0xffff_ffff_ffff_ffff_ffff_ffff_ffff_ffff, true),
      U128(0).subc(1))
    test[U128](h, (1, true),
      U128(0).subc(0xffff_ffff_ffff_ffff_ffff_ffff_ffff_ffff))

    test[I8](h, (0x7f, false), I8( 0x7e).subc(-1))
    test[I8](h, (-0x80, false), I8(-0x7f).subc( 1))
    test[I8](h, (-0x80, true), I8( 0x7f).subc(-1))
    test[I8](h, (0x7f, true), I8(-0x80).subc( 1))

    test[I16](h, (0x7fff, false), I16( 0x7ffe).subc(-1))
    test[I16](h, (-0x8000, false), I16(-0x7fff).subc( 1))
    test[I16](h, (-0x8000, true), I16( 0x7fff).subc(-1))
    test[I16](h, (0x7fff, true), I16(-0x8000).subc( 1))

    test[I32](h, (0x7fff_ffff, false), I32( 0x7fff_fffe).subc(-1))
    test[I32](h, (-0x8000_0000, false), I32(-0x7fff_ffff).subc( 1))
    test[I32](h, (-0x8000_0000, true), I32( 0x7fff_ffff).subc(-1))
    test[I32](h, (0x7fff_ffff, true), I32(-0x8000_0000).subc( 1))

    test[I64](h, (0x7fff_ffff_ffff_ffff, false),
      I64( 0x7fff_ffff_ffff_fffe).subc(-1))
    test[I64](h, (-0x8000_0000_0000_0000, false),
      I64(-0x7fff_ffff_ffff_ffff).subc( 1))
    test[I64](h, (-0x8000_0000_0000_0000, true),
      I64( 0x7fff_ffff_ffff_ffff).subc(-1))
    test[I64](h, (0x7fff_ffff_ffff_ffff, true),
      I64(-0x8000_0000_0000_0000).subc( 1))

    test[I128](h, (0x7fff_ffff_ffff_ffff_ffff_ffff_ffff_ffff, false),
      I128( 0x7fff_ffff_ffff_ffff_ffff_ffff_ffff_fffe).subc(-1))
    test[I128](h, (-0x8000_0000_0000_0000_0000_0000_0000_0000, false),
      I128(-0x7fff_ffff_ffff_ffff_ffff_ffff_ffff_ffff).subc( 1))
    test[I128](h, (-0x8000_0000_0000_0000_0000_0000_0000_0000, true),
      I128( 0x7fff_ffff_ffff_ffff_ffff_ffff_ffff_ffff).subc(-1))
    test[I128](h, (0x7fff_ffff_ffff_ffff_ffff_ffff_ffff_ffff, true),
      I128(-0x8000_0000_0000_0000_0000_0000_0000_0000).subc( 1))

class \nodoc\ iso _TestMulc is SafeArithmeticTest
  fun name(): String => "builtin/Mulc"

  fun apply(h: TestHelper) =>
    test[U8](h, (0x80, false), U8(0x40).mulc(2))
    test[U8](h, (0, false), U8(0x40).mulc(0))
    test[U8](h, (0, true), U8(0x80).mulc(2))
    test[U8](h, (1, true), U8(0xff).mulc(0xff))

    test[U16](h, (0x8000, false), U16(0x4000).mulc(2))
    test[U16](h, (0, false), U16(0x4000).mulc(0))
    test[U16](h, (0, true), U16(0x8000).mulc(2))
    test[U16](h, (1, true), U16(0xffff).mulc(0xffff))

    test[U32](h, (0x8000_0000, false), U32(0x4000_0000).mulc(2))
    test[U32](h, (0, false), U32(0x4000_0000).mulc(0))
    test[U32](h, (0, true), U32(0x8000_0000).mulc(2))
    test[U32](h, (1, true), U32(0xffff_ffff).mulc(0xffff_ffff))

    test[U64](h, (0x8000_0000_0000_0000, false),
      U64(0x4000_0000_0000_0000).mulc(2))
    test[U64](h, (0, false), U64(0x4000_0000_0000_0000).mulc(0))
    test[U64](h, (0, true), U64(0x8000_0000_0000_0000).mulc(2))
    test[U64](h, (1, true),
      U64(0xffff_ffff_ffff_ffff).mulc(0xffff_ffff_ffff_ffff))

    test[U128](h, (0x8000_0000_0000_0000_0000_0000_0000_0000, false),
      U128(0x4000_0000_0000_0000_0000_0000_0000_0000).mulc(2))
    test[U128](h, (0, false),
      U128(0x4000_0000_0000_0000_0000_0000_0000_0000).mulc(0))
    test[U128](h, (0, true),
      U128(0x8000_0000_0000_0000_0000_0000_0000_0000).mulc(2))
    test[U128](h, (1, true),
      U128(0xffff_ffff_ffff_ffff_ffff_ffff_ffff_ffff)
        .mulc(0xffff_ffff_ffff_ffff_ffff_ffff_ffff_ffff))

    test[I8](h, (0x40,  false), I8(0x20).mulc( 2))
    test[I8](h, (-0x40, false), I8(0x20).mulc(-2))
    test[I8](h, (-0x7f, false), I8(0x7f).mulc(-1))
    test[I8](h, (-0x80, true),  I8(0x40).mulc( 2))
    test[I8](h, (-0x80, false), I8(0x40).mulc(-2))
    test[I8](h, (0x7e,  true),  I8(0x41).mulc(-2))

    test[I16](h, (0x4000,  false), I16(0x2000).mulc( 2))
    test[I16](h, (-0x4000, false), I16(0x2000).mulc(-2))
    test[I16](h, (-0x7fff, false), I16(0x7fff).mulc(-1))
    test[I16](h, (-0x8000, true),  I16(0x4000).mulc( 2))
    test[I16](h, (-0x8000, false), I16(0x4000).mulc(-2))
    test[I16](h, (0x7ffe,  true),  I16(0x4001).mulc(-2))

    test[I32](h, (0x4000_0000,  false), I32(0x2000_0000).mulc( 2))
    test[I32](h, (-0x4000_0000, false), I32(0x2000_0000).mulc(-2))
    test[I32](h, (-0x7fff_ffff, false), I32(0x7fff_ffff).mulc(-1))
    test[I32](h, (-0x8000_0000, true),  I32(0x4000_0000).mulc( 2))
    test[I32](h, (-0x8000_0000, false), I32(0x4000_0000).mulc(-2))
    test[I32](h, (0x7fff_fffe,  true),  I32(0x4000_0001).mulc(-2))

    test[I64](h, (0x4000_0000_0000_0000,  false),
      I64(0x2000_0000_0000_0000).mulc( 2))
    test[I64](h, (-0x4000_0000_0000_0000, false),
      I64(0x2000_0000_0000_0000).mulc(-2))
    test[I64](h, (-0x7fff_ffff_ffff_ffff, false),
      I64(0x7fff_ffff_ffff_ffff).mulc(-1))
    test[I64](h, (-0x8000_0000_0000_0000, true),
      I64(0x4000_0000_0000_0000).mulc( 2))
    test[I64](h, (-0x8000_0000_0000_0000, false),
      I64(0x4000_0000_0000_0000).mulc(-2))
    test[I64](h, (0x7fff_ffff_ffff_fffe,  true),
      I64(0x4000_0000_0000_0001).mulc(-2))

    test[I128](h, ( 0x4000_0000_0000_0000_0000_0000_0000_0000,  false),
      I128( 0x2000_0000_0000_0000_0000_0000_0000_0000).mulc( 2))
    test[I128](h, (-0x4000_0000_0000_0000_0000_0000_0000_0000, false),
      I128(0x2000_0000_0000_0000_0000_0000_0000_0000).mulc(-2))
    test[I128](h, (-0x7fff_ffff_ffff_ffff_ffff_ffff_ffff_ffff, false),
      I128(0x7fff_ffff_ffff_ffff_ffff_ffff_ffff_ffff).mulc(-1))
    test[I128](h, (-0x8000_0000_0000_0000_0000_0000_0000_0000, true),
      I128(0x4000_0000_0000_0000_0000_0000_0000_0000).mulc( 2))
    test[I128](h, (-0x8000_0000_0000_0000_0000_0000_0000_0000, false),
      I128(0x4000_0000_0000_0000_0000_0000_0000_0000).mulc(-2))
    test[I128](h, (0x7fff_ffff_ffff_ffff_ffff_ffff_ffff_fffe,  true),
      I128(0x4000_0000_0000_0000_0000_0000_0000_0001).mulc(-2))

class \nodoc\ iso _TestDivc is SafeArithmeticTest
  fun name(): String => "builtin/Divc"

  fun apply(h: TestHelper) =>
    test[U8](h, (0x20, false), U8(0x40).divc(2))
    test_overflow[U8](h, U8(0x40).divc(0))

    test[U16](h, (0x20, false), U16(0x40).divc(2))
    test_overflow[U16](h, U16(0x40).divc(0))

    test[U32](h, (0x20, false), U32(0x40).divc(2))
    test_overflow[U32](h, U32(0x40).divc(0))

    test[U64](h, (0x20, false), U64(0x40).divc(2))
    test_overflow[U64](h, U64(0x40).divc(0))

    test[ULong](h, (0x20, false), ULong(0x40).divc(2))
    test_overflow[ULong](h, ULong(0x40).divc(0))

    test[USize](h, (0x20, false), USize(0x40).divc(2))
    test_overflow[USize](h, USize(0x40).divc(0))

    test[U128](h, (0x20, false), U128(0x40).divc(2))
    test_overflow[U128](h, U128(0x40).divc(0))

    test[I8](h, (0x20, false), I8(0x40).divc(2))
    test_overflow[I8](h, I8(0x40).divc(0))
    test[I8](h, (I8.min_value(), true), I8.min_value().divc(I8(-1)))

    test[I16](h, (0x20, false), I16(0x40).divc(2))
    test_overflow[I16](h, I16(0x40).divc(0))
    test[I16](h, (I16.min_value(), true), I16.min_value().divc(I16(-1)))

    test[I32](h, (0x20, false), I32(0x40).divc(2))
    test_overflow[I32](h, I32(0x40).divc(0))
    test[I32](h, (I32.min_value(), true), I32.min_value().divc(I32(-1)))

    test[I64](h, (0x20, false), I64(0x40).divc(2))
    test_overflow[I64](h, I64(0x40).divc(0))
    test[I64](h, (I64.min_value(), true), I64.min_value().divc(I64(-1)))

    test[ILong](h, (0x20, false), ILong(0x40).divc(2))
    test_overflow[ILong](h, ILong(0x40).divc(0))
    test[ILong](h, (ILong.min_value(), true), ILong.min_value().divc(ILong(-1)))

    test[ISize](h, (0x20, false), ISize(0x40).divc(2))
    test_overflow[ISize](h, ISize(0x40).divc(0))
    test[ISize](h, (ISize.min_value(), true), ISize.min_value().divc(ISize(-1)))

    test[I128](h, (0x20, false), I128(0x40).divc(2))
    test_overflow[I128](h, I128(0x40).divc(0))
    test[I128](h, (I128.min_value(), true), I128.min_value().divc(I128(-1)))

class \nodoc\ iso _TestFldc is SafeArithmeticTest
  fun name(): String => "builtin/Fldc"

  fun apply(h: TestHelper) =>
    test[U8](h, (0x20, false), U8(0x40).fldc(2))
    test_overflow[U8](h, U8(0x40).fldc(0))

    test[U16](h, (0x20, false), U16(0x40).fldc(2))
    test_overflow[U16](h, U16(0x40).fldc(0))

    test[U32](h, (0x20, false), U32(0x40).fldc(2))
    test_overflow[U32](h, U32(0x40).fldc(0))

    test[U64](h, (0x20, false), U64(0x40).fldc(2))
    test_overflow[U64](h, U64(0x40).fldc(0))

    test[ULong](h, (0x20, false), ULong(0x40).fldc(2))
    test_overflow[ULong](h, ULong(0x40).fldc(0))

    test[USize](h, (0x20, false), USize(0x40).fldc(2))
    test_overflow[USize](h, USize(0x40).fldc(0))

    test[U128](h, (0x20, false), U128(0x40).fldc(2))
    test_overflow[U128](h, U128(0x40).fldc(0))

    test[I8](h, (0x20, false), I8(0x40).fldc(2))
    test_overflow[I8](h, I8(0x40).fldc(0))
    test[I8](h, (I8.min_value(), true), I8.min_value().fldc(I8(-1)))

    test[I16](h, (0x20, false), I16(0x40).fldc(2))
    test_overflow[I16](h, I16(0x40).fldc(0))
    test[I16](h, (I16.min_value(), true), I16.min_value().fldc(I16(-1)))

    test[I32](h, (0x20, false), I32(0x40).fldc(2))
    test_overflow[I32](h, I32(0x40).fldc(0))
    test[I32](h, (I32.min_value(), true), I32.min_value().fldc(I32(-1)))

    test[I64](h, (0x20, false), I64(0x40).fldc(2))
    test_overflow[I64](h, I64(0x40).fldc(0))
    test[I64](h, (I64.min_value(), true), I64.min_value().fldc(I64(-1)))

    test[ILong](h, (0x20, false), ILong(0x40).fldc(2))
    test_overflow[ILong](h, ILong(0x40).fldc(0))
    test[ILong](h, (ILong.min_value(), true), ILong.min_value().fldc(ILong(-1)))

    test[ISize](h, (0x20, false), ISize(0x40).fldc(2))
    test_overflow[ISize](h, ISize(0x40).fldc(0))
    test[ISize](h, (ISize.min_value(), true), ISize.min_value().fldc(ISize(-1)))

    test[I128](h, (0x20, false), I128(0x40).fldc(2))
    test_overflow[I128](h, I128(0x40).fldc(0))
    test[I128](h, (I128.min_value(), true), I128.min_value().fldc(I128(-1)))

class \nodoc\ iso _TestRemc is SafeArithmeticTest
  fun name(): String => "builtin/Remc"

  fun apply(h: TestHelper) =>
    test[U8](h, (0x01, false), U8(0x41).remc(2))
    test_overflow[U8](h, U8(0x40).remc(0))

    test[U16](h, (0x01, false), U16(0x41).remc(2))
    test_overflow[U16](h, U16(0x40).remc(0))

    test[U32](h, (0x01, false), U32(0x41).remc(2))
    test_overflow[U32](h, U32(0x40).remc(0))

    test[U64](h, (0x01, false), U64(0x41).remc(2))
    test_overflow[U64](h, U64(0x40).remc(0))

    test[U128](h, (0x01, false), U128(0x41).remc(2))
    test_overflow[U128](h, U128(0x40).remc(0))

    test[ULong](h, (0x01, false), ULong(0x41).remc(2))
    test_overflow[ULong](h, ULong(0x40).remc(0))

    test[USize](h, (0x01, false), USize(0x41).remc(2))
    test_overflow[USize](h, USize(0x40).remc(0))

    test[I8](h, (0x01, false), I8(0x41).remc(2))
    test[I8](h, (-0x01, false), I8(-0x41).remc(2))
    test[I8](h, (-0x02, false), I8(-0x41).remc(-3))
    test_overflow[I8](h, I8(0x40).remc(0))
    test_overflow[I8](h, I8(-0x40).remc(0))
    test[I8](h, (I8(0), true), I8.min_value().remc(I8(-1)))

    test[I16](h, (0x01, false), I16(0x41).remc(2))
    test[I16](h, (-0x01, false), I16(-0x41).remc(2))
    test[I16](h, (-0x02, false), I16(-0x41).remc(-3))
    test_overflow[I16](h, I16(0x40).remc(0))
    test_overflow[I16](h, I16(-0x40).remc(0))
    test[I16](h, (I16(0), true), I16.min_value().remc(I16(-1)))

    test[I32](h, (0x01, false), I32(0x41).remc(2))
    test[I32](h, (-0x01, false), I32(-0x41).remc(2))
    test[I32](h, (-0x02, false), I32(-0x41).remc(-3))
    test_overflow[I32](h, I32(0x40).remc(0))
    test_overflow[I32](h, I32(-0x40).remc(0))
    test[I32](h, (I32(0), true), I32.min_value().remc(I32(-1)))

    test[I64](h, (0x01, false), I64(0x41).remc(2))
    test[I64](h, (-0x01, false), I64(-0x41).remc(2))
    test[I64](h, (-0x02, false), I64(-0x41).remc(-3))
    test_overflow[I64](h, I64(0x40).remc(0))
    test_overflow[I64](h, I64(-0x40).remc(0))
    test[I64](h, (I64(0), true), I64.min_value().remc(I64(-1)))

    test[I128](h, (0x01, false), I128(0x41).remc(2))
    test[I128](h, (-0x01, false), I128(-0x41).remc(2))
    test[I128](h, (-0x02, false), I128(-0x41).remc(-3))
    test_overflow[I128](h, I128(0x40).remc(0))
    test_overflow[I128](h, I128(-0x40).remc(0))
    test[I128](h, (I128(0), true), I128.min_value().remc(I128(-1)))

    test[ILong](h, (0x01, false), ILong(0x41).remc(2))
    test[ILong](h, (-0x01, false), ILong(-0x41).remc(2))
    test[ILong](h, (-0x02, false), ILong(-0x41).remc(-3))
    test_overflow[ILong](h, ILong(0x40).remc(0))
    test_overflow[ILong](h, ILong(-0x40).remc(0))
    test[ILong](h, (ILong(0), true), ILong.min_value().remc(ILong(-1)))

    test[ISize](h, (0x01, false), ISize(0x41).remc(2))
    test[ISize](h, (-0x01, false), ISize(-0x41).remc(2))
    test[ISize](h, (-0x02, false), ISize(-0x41).remc(-3))
    test_overflow[ISize](h, ISize(0x40).remc(0))
    test_overflow[ISize](h, ISize(-0x40).remc(0))
    test[ISize](h, (ISize(0), true), ISize.min_value().remc(ISize(-1)))

class \nodoc\ iso _TestModc is SafeArithmeticTest
  fun name(): String => "builtin/Modc"

  fun apply(h: TestHelper) =>
    test[U8](h, (0x01, false), U8(0x41).modc(2))
    test_overflow[U8](h, U8(0x40).modc(0))

    test[U16](h, (0x01, false), U16(0x41).modc(2))
    test_overflow[U16](h, U16(0x40).modc(0))

    test[U32](h, (0x01, false), U32(0x41).modc(2))
    test_overflow[U32](h, U32(0x40).modc(0))

    test[U64](h, (0x01, false), U64(0x41).modc(2))
    test_overflow[U64](h, U64(0x40).modc(0))

    test[U128](h, (0x01, false), U128(0x41).modc(2))
    test_overflow[U128](h, U128(0x40).modc(0))

    test[ULong](h, (0x01, false), ULong(0x41).modc(2))
    test_overflow[ULong](h, ULong(0x40).modc(0))

    test[USize](h, (0x01, false), USize(0x41).modc(2))
    test_overflow[USize](h, USize(0x40).modc(0))

    test[I8](h, (0x01, false), I8(0x41).modc(2))
    test[I8](h, (0x01, false), I8(-0x41).modc(2))
    test[I8](h, (-0x02, false), I8(-0x41).modc(-3))
    test_overflow[I8](h, I8(0x40).modc(0))
    test_overflow[I8](h, I8(-0x40).modc(0))
    test[I8](h, (I8(0), true), I8.min_value().modc(I8(-1)))

    test[I16](h, (0x01, false), I16(0x41).modc(2))
    test[I16](h, (0x01, false), I16(-0x41).modc(2))
    test[I16](h, (-0x02, false), I16(-0x41).modc(-3))
    test_overflow[I16](h, I16(0x40).modc(0))
    test_overflow[I16](h, I16(-0x40).modc(0))
    test[I16](h, (I16(0), true), I16.min_value().modc(I16(-1)))

    test[I32](h, (0x01, false), I32(0x41).modc(2))
    test[I32](h, (0x01, false), I32(-0x41).modc(2))
    test[I32](h, (-0x02, false), I32(-0x41).modc(-3))
    test_overflow[I32](h, I32(0x40).modc(0))
    test_overflow[I32](h, I32(-0x40).modc(0))
    test[I32](h, (I32(0), true), I32.min_value().modc(I32(-1)))

    test[I64](h, (0x01, false), I64(0x41).modc(2))
    test[I64](h, (0x01, false), I64(-0x41).modc(2))
    test[I64](h, (-0x02, false), I64(-0x41).modc(-3))
    test_overflow[I64](h, I64(0x40).modc(0))
    test_overflow[I64](h, I64(-0x40).modc(0))
    test[I64](h, (I64(0), true), I64.min_value().modc(I64(-1)))

    test[I128](h, (0x01, false), I128(0x41).modc(2))
    test[I128](h, (0x01, false), I128(-0x41).modc(2))
    test[I128](h, (-0x02, false), I128(-0x41).modc(-3))
    test_overflow[I128](h, I128(0x40).modc(0))
    test_overflow[I128](h, I128(-0x40).modc(0))
    test[I128](h, (I128(0), true), I128.min_value().modc(I128(-1)))

    test[ILong](h, (0x01, false), ILong(0x41).modc(2))
    test[ILong](h, (0x01, false), ILong(-0x41).modc(2))
    test[ILong](h, (-0x02, false), ILong(-0x41).modc(-3))
    test_overflow[ILong](h, ILong(0x40).modc(0))
    test_overflow[ILong](h, ILong(-0x40).modc(0))
    test[ILong](h, (ILong(0), true), ILong.min_value().modc(ILong(-1)))

    test[ISize](h, (0x01, false), ISize(0x41).modc(2))
    test[ISize](h, (0x01, false), ISize(-0x41).modc(2))
    test[ISize](h, (-0x02, false), ISize(-0x41).modc(-3))
    test_overflow[ISize](h, ISize(0x40).modc(0))
    test_overflow[ISize](h, ISize(-0x40).modc(0))
    test[ISize](h, (ISize(0), true), ISize.min_value().modc(ISize(-1)))

primitive \nodoc\ _CommonPartialArithmeticTests[T: (Integer[T] val & Int)]
  fun apply(h: TestHelper)? =>
    //addition
    h.assert_error({()? => T.max_value() +? T(1) })
    h.assert_eq[T](T.max_value(), T.max_value() +? T(0))

    // subtraction
    h.assert_error({()? => T.min_value() -? T(1) })
    h.assert_eq[T](T(3), T(10) -? T(7))

    // multiplication
    h.assert_error({()? => T.max_value() *? T(2) })
    h.assert_eq[T](T(30), T(10) *? T(3))

    // division
    h.assert_error({()? => T(1) /? T(0) })
    h.assert_eq[T](T(5), T(10) /? T(2))

    // floored division
    h.assert_error({()? => T(1).fld_partial(T(0))? })
    h.assert_eq[T](T(5), T(10).fld_partial(T(2))?)

    // remainder
    h.assert_error({()? => T(2) %? T(0) })
    h.assert_eq[T](T(1), T(11) %? T(2))

    // modulo
    h.assert_error({()? => T(2) %%? T(0) })
    h.assert_eq[T](T(1), T(11) %%? T(2))

    // divrem
    h.assert_error({()? => T(3).divrem_partial(T(0))? })
    (let divr, let remr) = T(11).divrem_partial(T(2))?
    h.assert_eq[T](T(5), divr)
    h.assert_eq[T](T(1), remr)

primitive \nodoc\ _UnsignedPartialArithmeticTests[T: (Integer[T] val & Unsigned)]
  fun apply(h: TestHelper) =>
    // division
    h.assert_no_error({()? => T.min_value() /? T(-1) })

    // floored division
    h.assert_no_error({()? => T.min_value().fld_partial(T(-1))? })

    // remainder
    h.assert_no_error({()? => T.min_value() %? T(-1) })

    // modulo
    h.assert_no_error({()? => T.min_value() %%? T(-1) })
    h.assert_no_error({()? => h.assert_eq[T](5, T(13)  %%?  8) })

    // divrem
    h.assert_no_error({()? => T.min_value().divrem_partial(T(-1))? })

primitive \nodoc\ _SignedPartialArithmeticTests[T: (Integer[T] val & Signed)]
  fun apply(h: TestHelper) =>
    // addition
    h.assert_error({()? => T.min_value() +? T(-1) })

    // subtraction
    h.assert_error({()? => T.max_value() -? T(-1) })

    // multiplication
    h.assert_error({()? => T.min_value() *? T(-2) })

    // division
    h.assert_error({()? => T.min_value() /? T(-1) })

    // floored division
    h.assert_error({()? => T.min_value().fld_partial(T(-1))? })

    // remainder
    h.assert_error({()? => T.min_value() %? T(-1) })

    // modulo
    h.assert_error({()? => T(-13) %%? T(0)})
    h.assert_error({()? => T.min_value() %%? -1 })

    h.assert_no_error(
      {()? =>
        h.assert_eq[T](3, T(-13) %%?  8)
      })
    h.assert_no_error(
      {()? =>
        h.assert_eq[T](-3, T(13)  %%? -8)
      })
    h.assert_no_error(
      {()? =>
        h.assert_eq[T](-5, T(-13) %%? -8)
      })

    // divrem
    h.assert_error({()? => T.min_value().divrem_partial(T(-1))? })

class \nodoc\ iso _TestSignedPartialArithmetic is UnitTest
  fun name(): String => "builtin/PartialArithmetic/signed"

  fun apply(h: TestHelper)? =>
    _CommonPartialArithmeticTests[I8](h)?
    _SignedPartialArithmeticTests[I8](h)
    _CommonPartialArithmeticTests[I16](h)?
    _SignedPartialArithmeticTests[I16](h)
    _CommonPartialArithmeticTests[I32](h)?
    _SignedPartialArithmeticTests[I32](h)
    _CommonPartialArithmeticTests[I64](h)?
    _SignedPartialArithmeticTests[I64](h)
    _CommonPartialArithmeticTests[I128](h)?
    _SignedPartialArithmeticTests[I128](h)
    _CommonPartialArithmeticTests[ILong](h)?
    _SignedPartialArithmeticTests[ILong](h)
    _CommonPartialArithmeticTests[ISize](h)?
    _SignedPartialArithmeticTests[ISize](h)

class \nodoc\ iso _TestUnsignedPartialArithmetic is UnitTest
  fun name(): String => "builtin/PartialArithmetic/unsigned"
  fun apply(h: TestHelper)? =>
    _CommonPartialArithmeticTests[U8](h)?
    _UnsignedPartialArithmeticTests[U8](h)
    _CommonPartialArithmeticTests[U16](h)?
    _UnsignedPartialArithmeticTests[U16](h)
    _CommonPartialArithmeticTests[U32](h)?
    _UnsignedPartialArithmeticTests[U32](h)
    _CommonPartialArithmeticTests[U64](h)?
    _UnsignedPartialArithmeticTests[U64](h)
    _CommonPartialArithmeticTests[U128](h)?
    _UnsignedPartialArithmeticTests[U128](h)
    _CommonPartialArithmeticTests[ULong](h)?
    _UnsignedPartialArithmeticTests[ULong](h)
    _CommonPartialArithmeticTests[USize](h)?
    _UnsignedPartialArithmeticTests[USize](h)

class \nodoc\ iso _TestNextPow2 is UnitTest
  """
  Test power of 2 computations.
  """
  fun name(): String => "builtin/NextPow2"

  fun apply(h: TestHelper) =>
    h.assert_eq[U8](32, U8(17).next_pow2())
    h.assert_eq[U8](16, U8(16).next_pow2())
    h.assert_eq[U8](1, U8(0).next_pow2())
    h.assert_eq[U8](1, U8.max_value().next_pow2())

    h.assert_eq[U16](32, U16(17).next_pow2())
    h.assert_eq[U16](16, U16(16).next_pow2())
    h.assert_eq[U16](1, U16(0).next_pow2())
    h.assert_eq[U16](1, U16.max_value().next_pow2())

    h.assert_eq[U32](32, U32(17).next_pow2())
    h.assert_eq[U32](16, U32(16).next_pow2())
    h.assert_eq[U32](1, U32(0).next_pow2())
    h.assert_eq[U32](1, U32.max_value().next_pow2())

    h.assert_eq[U64](32, U64(17).next_pow2())
    h.assert_eq[U64](16, U64(16).next_pow2())
    h.assert_eq[U64](1, U64(0).next_pow2())
    h.assert_eq[U64](1, U64.max_value().next_pow2())

    h.assert_eq[ULong](32, ULong(17).next_pow2())
    h.assert_eq[ULong](16, ULong(16).next_pow2())
    h.assert_eq[ULong](1, ULong(0).next_pow2())
    h.assert_eq[ULong](1, ULong.max_value().next_pow2())

    h.assert_eq[USize](32, USize(17).next_pow2())
    h.assert_eq[USize](16, USize(16).next_pow2())
    h.assert_eq[USize](1, USize(0).next_pow2())
    h.assert_eq[USize](1, USize.max_value().next_pow2())

    h.assert_eq[U128](32, U128(17).next_pow2())
    h.assert_eq[U128](16, U128(16).next_pow2())
    h.assert_eq[U128](1, U128(0).next_pow2())
    h.assert_eq[U128](1, U128.max_value().next_pow2())

class \nodoc\ iso _TestNumberConversionSaturation is UnitTest
  """
  Test saturation semantics for floating point/integer conversions.
  """
  fun name(): String => "builtin/NumberConversionSaturation"

  fun apply(h: TestHelper) =>
    float_to_ints[F32](h)
    float_to_ints[F64](h)
    float_to_int[F64, U128](h)

    h.assert_eq[U128](0, F32.min_value().u128())
    h.assert_eq[U128](U128.max_value(), (F32(1) / 0).u128())
    h.assert_eq[U128](0, (F32(-1) / 0).u128())

    // A NaN whose lowest payload bit is set, positive and negative.
    let nan_pos = F64.from_bits(0x7FF8_0000_0000_0001)
    let nan_neg = F64.from_bits(0xFFF8_0000_0000_0001)
    h.assert_eq[I128](0, nan_pos.i128())
    h.assert_eq[I128](0, nan_neg.i128())
    h.assert_eq[U128](0, nan_pos.u128())
    h.assert_eq[U128](0, nan_neg.u128())

    h.assert_eq[F32](F32(1) / 0, U128.max_value().f32())

    h.assert_eq[F32](F32(1) / 0, F64.max_value().f32())
    h.assert_eq[F32](-F32(1) / 0, F64.min_value().f32())
    h.assert_eq[F32](F32(1) / 0, (F64(1) / 0).f32())
    h.assert_eq[F32](-F32(1) / 0, (-F64(1) / 0).f32())

    // F64 values between F32.max and the IEEE rounding boundary
    // (F32.max + 2^103) round to F32.max, not inf.
    let f32_max = F32.max_value()
    let above = F64.from_bits(f32_max.f64().bits() + 1)
    h.assert_eq[F32](f32_max, above.f32())
    h.assert_eq[F32](-f32_max, (-above).f32())

    // The rounding boundary itself (0x47EFFFFFF0000000) rounds to inf
    // (ties go to even, and F32.max has an odd mantissa).
    h.assert_eq[F32](F32(1) / 0, F64.from_bits(0x47EFFFFFF0000000).f32())
    h.assert_eq[F32](-F32(1) / 0, (-F64.from_bits(0x47EFFFFFF0000000)).f32())

    // The F64 just below the boundary rounds to F32.max.
    h.assert_eq[F32](f32_max, F64.from_bits(0x47EFFFFFEFFFFFFF).f32())
    h.assert_eq[F32](-f32_max, (-F64.from_bits(0x47EFFFFFEFFFFFFF)).f32())

    // U128 value between F32.max and the rounding boundary rounds to F32.max.
    h.assert_eq[F32](f32_max,
      (f32_max.u128() + (U128(1) << 75)).f32())

  fun float_to_ints[A: (Float & Real[A])](h: TestHelper) =>
    float_to_int[A, I8](h)
    float_to_int[A, I16](h)
    float_to_int[A, I32](h)
    float_to_int[A, I64](h)
    float_to_int[A, ILong](h)
    float_to_int[A, ISize](h)
    float_to_int[A, I128](h)

    float_to_int[A, U8](h)
    float_to_int[A, U16](h)
    float_to_int[A, U32](h)
    float_to_int[A, U64](h)
    float_to_int[A, ULong](h)
    float_to_int[A, USize](h)

  fun float_to_int[A: (Float & Real[A]), B: (Number & Real[B])](
    h: TestHelper)
  =>
    h.assert_eq[B](B.max_value(), B.from[A](A.max_value()))
    h.assert_eq[B](B.min_value(), B.from[A](A.min_value()))

    let inf = A.from[I8](1) / A.from[I8](0)
    h.assert_eq[B](B.max_value(), B.from[A](inf))
    h.assert_eq[B](B.min_value(), B.from[A](-inf))

    let nan = A.from[I8](0) / A.from[I8](0)
    h.assert_eq[B](B.from[I8](0), B.from[A](nan))

struct _TestStruct
  var i: U32 = 0
  new create() => None

class \nodoc\ iso _TestNullablePointer is UnitTest
  """
  Test the NullablePointer type.
  """
  fun name(): String => "builtin/NullablePointer"

  fun apply(h: TestHelper) ? =>
    let a = NullablePointer[_TestStruct].none()
    h.assert_true(a.is_none())

    h.assert_error({() ? => let from_a = a()? })

    let s = _TestStruct
    s.i = 7

    let b = NullablePointer[_TestStruct](s)
    h.assert_false(b.is_none())

    let from_b = b()?
    h.assert_eq[U32](s.i, from_b.i)

class \nodoc\ iso _TestLambdaCapture is UnitTest
  """
  Test free variable capture in lambdas.
  """
  fun name(): String => "builtin/LambdaCapture"

  fun apply(h: TestHelper) =>
    let x = "hi"
    let f = {(y: String): String => x + y}
    h.assert_eq[String]("hi there", f(" there"))

class \nodoc\ iso _SubnormalF64RoundtripProperty is Property[U64]
  """
  Verifies that f64() accepts the string representation of every subnormal F64.
  Adjacent subnormals may format to the same string, so the parsed value may
  differ in its low bits; the property under test is that parsing succeeds.
  """
  fun name(): String => "builtin/String.f64/subnormal-roundtrip"

  fun gen(): Generator[U64] =>
    Generator[U64](
      object is GenObj[U64]
        fun generate(rnd: Randomness): U64 =>
          let sign = rnd.u64(0, 1) << 63
          let mant = rnd.u64(1, 0x000F_FFFF_FFFF_FFFF)
          sign or mant
      end)

  fun ref property(bits: U64, ph: PropertyHelper) =>
    let value = F64.from_bits(bits)
    let s: String val = value.string()
    try
      s.f64()?
    else
      ph.fail("f64() errored on subnormal; bits=" + bits.string() +
        " string=\"" + s + "\"")
    end

class \nodoc\ iso _SubnormalF32RoundtripProperty is Property[U32]
  """
  Verifies that f32() accepts the string representation of every subnormal F32.
  Adjacent subnormals may format to the same string, so the parsed value may
  differ in its low bits; the property under test is that parsing succeeds.
  """
  fun name(): String => "builtin/String.f32/subnormal-roundtrip"

  fun gen(): Generator[U32] =>
    Generator[U32](
      object is GenObj[U32]
        fun generate(rnd: Randomness): U32 =>
          let sign = rnd.u32(0, 1) << 31
          let mant = rnd.u32(1, 0x007F_FFFF)
          sign or mant
      end)

  fun ref property(bits: U32, ph: PropertyHelper) =>
    let value = F32.from_bits(bits)
    let s: String val = value.string()
    try
      s.f32()?
    else
      ph.fail("f32() errored on subnormal; bits=" + bits.string() +
        " string=\"" + s + "\"")
    end

class \nodoc\ iso _TestArrayCPointerAt is UnitTest
  """
  `cpointer_at` returns a pointer inside the allocation. It raises for any
  offset at or past the allocation's end, except offset 0.
  """
  fun name(): String => "builtin/Array.cpointer_at"

  fun apply(h: TestHelper) ? =>
    let empty = Array[U32]
    h.assert_true(empty.cpointer_at(0)? == empty.cpointer())
    _raises(h, empty, 1, "empty, offset 1")

    let a = Array[U32].init(7, 5)
    let last = a.space() - 1
    h.assert_true(a.cpointer_at(0)? == a.cpointer())
    h.assert_eq[USize](a.cpointer().usize() + (last * U32(0).bytewidth()),
      a.cpointer_at(last)?.usize())
    _raises(h, a, a.space(), "offset space()")
    _raises(h, a, a.space() + 1, "offset space() + 1")
    _raises(h, a, USize.max_value(), "offset USize.max_value()")

    let whole: Array[U8] val = recover val Array[U8].init(1, 16) end
    let view = whole.trim(4, 10)
    h.assert_eq[USize](6, view.space())
    h.assert_eq[USize](whole.cpointer().usize() + 4, view.cpointer().usize())
    h.assert_eq[USize](view.cpointer().usize() + (view.space() - 1),
      view.cpointer_at(view.space() - 1)?.usize())
    _raises(h, view, view.space(), "trimmed view, offset space()")

    let original = recover iso Array[U8].init(1, 16) end
    let original_space = original.space()
    (let left, let right) = (consume original).chop(6)
    h.assert_eq[USize](6, left.space())
    h.assert_eq[USize](left.cpointer().usize() + 6, right.cpointer().usize())
    _raises(h, consume left, 6, "chopped left half, offset 6")
    let right_space = original_space - 6
    h.assert_eq[USize](right_space, right.space())
    h.assert_eq[USize](right.cpointer().usize() + (right_space - 1),
      right.cpointer_at(right_space - 1)?.usize())
    _raises(h, consume right, right_space, "chopped right half, offset space()")

  fun _raises[A: Any val](h: TestHelper, a: Array[A] box, offset: USize,
    what: String)
  =>
    try
      a.cpointer_at(offset)?
      h.fail("cpointer_at didn't raise: " + what)
    end

class \nodoc\ iso _TestStringCPointerAt is UnitTest
  """
  `cpointer_at` returns a pointer inside the allocation. It raises for any
  offset at or past the allocation's end, except offset 0, whether or not the
  string is null-terminated.
  """
  fun name(): String => "builtin/String.cpointer_at"

  fun apply(h: TestHelper) ? =>
    let s = String(9) .> append("abcde")
    h.assert_true(s.is_null_terminated())
    // A null-terminated string's allocation is one byte larger than `space()`.
    let alloc = s.space() + 1
    h.assert_true(s.cpointer_at(0)? == s.cpointer())
    h.assert_eq[USize](s.cpointer().usize() + (alloc - 1),
      s.cpointer_at(alloc - 1)?.usize())
    _raises(h, s, alloc, "null-terminated, offset alloc")
    _raises(h, s, alloc + 1, "null-terminated, offset alloc + 1")
    _raises(h, s, USize.max_value(), "offset USize.max_value()")

    (let left, let right) =
      (recover iso String(8) .> append("abcdefgh") end).chop(3)
    h.assert_false(left.is_null_terminated())
    h.assert_eq[USize](3, left.space())
    h.assert_eq[USize](left.cpointer().usize() + 3, right.cpointer().usize())
    h.assert_eq[USize](left.cpointer().usize() + 2,
      left.cpointer_at(2)?.usize())
    let chopped: String val = consume left
    _raises(h, chopped, 3, "chopped left half, offset 3")
    _raises(h, chopped, 4, "chopped left half, offset 4")
    _raises(h, chopped, USize.max_value(),
      "chopped left half, offset USize.max_value()")
    h.assert_true(right.cpointer_at(0)? == right.cpointer())

    // Chopping at 0 leaves a left half with no allocation.
    (let none, _) = (recover iso String(4) .> append("abcd") end).chop(0)
    h.assert_eq[USize](0, none.space())
    h.assert_true(none.cpointer_at(0)? == none.cpointer())
    _raises(h, consume none, 1, "no allocation, offset 1")

  fun _raises(h: TestHelper, s: String box, offset: USize, what: String) =>
    try
      s.cpointer_at(offset)?
      h.fail("cpointer_at didn't raise: " + what)
    end
