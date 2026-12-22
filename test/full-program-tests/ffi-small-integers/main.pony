use @return_i8[I32](x: I8)
use @return_u8[U32](x: U8)
use @return_i16[I32](x: I16)
use @return_u16[U32](x: U16)
use @return_bool[U32](x: Bool)
use @return_by_value[I32](p: Point \by_value\, x: I8)
use @return_variadic[I32](count: I32, ...)
use @return_pointer[@{(I8): I32}]()
use @call_i8[I32](f: @{(U32): I8}, x: U32)
use @call_u16[U32](f: @{(U32): U16}, x: U32)
use @call_bool[U32](f: @{(U32): Bool}, x: U32)
use @call_method_i8[I32](receiver: ToI8, f: Pointer[None])
use @call_export_i8[I32](x: U32)
use @call_export_u16[U32](x: U32)
use @pony_exitcode[None](code: I32)

struct Point
  var x: F64 = 0

primitive \c_api\ Cut
  fun i8(x: U32): I8 => x.i8()
  fun u16(x: U32): U16 => x.u16()

interface val ToI8
  fun i8(): I8

class val Cutter
  let _x: U32

  new val create(x: U32) => _x = x

  fun i8(): I8 => _x.i8()

// C must get the value of an integer that's smaller than 32 bits, and not other
// bits from the number that it was cut from. The numbers here depend on the
// number of program arguments, so the compiler can't compute the results. The
// exit code is 1 if every check passes. Otherwise, it's the number of a failed
// check.
actor Main
  var _result: I32 = 1

  new create(env: Env) =>
    let big = env.args.size().u32() + 0x7FFFE // 0x7FFFF
    let point: Point = Point

    check(2, @return_i8(big.i8()) == -1)
    check(3, @return_u8(big.u8()) == 0xFF)
    check(4, @return_i16(big.i16()) == -1)
    check(5, @return_u16(big.u16()) == 0xFFFF)
    check(6, @return_bool(big > 5) == 1)
    check(7, @return_by_value(point, big.i8()) == -1)
    check(8, @return_variadic(1, big.i8()) == -1)
    let pointer = @return_pointer()
    check(9, pointer(big.i8()) == -1)
    check(10, @call_i8(@{(x: U32): I8 => x.i8()}, big) == -1)
    check(11, @call_u16(@{(x: U32): U16 => x.u16()}, big) == 0xFFFF)
    check(12, @call_export_i8(big) == -1)
    check(13, @call_export_u16(big) == 0xFFFF)
    let cutter = Cutter(big)
    check(14, @call_method_i8(cutter, addressof cutter.i8) == -1)
    check(15, call_method(cutter) == -1)
    check(16, call_method(big) == -1)
    check(17, @call_bool(@{(x: U32): Bool => (x and 1) != 0}, big) == 1)
    @pony_exitcode(_result)

  fun call_method(receiver: ToI8): I32 =>
    @call_method_i8(receiver, addressof receiver.i8)

  fun ref check(number: I32, passed: Bool) =>
    if not passed then _result = number end
