use @union_i64[I64](x: I64 box)
use @union_i32[I32](x: I32 box)
use @union_u8[U8](x: U8 box)
use @union_f32[F32](x: F32 box)
use @union_f64[F64](x: F64 box)
use @union_bool[Bool](x: Bool box)
use @union_second[I64](a: U8, b: I64 box)
use @union_variadic[I64](x: I64 box, ...)
use @union_by_value[F64](p: Point \by_value\, k: F64 box)
use @union_by_value_i32[I32](p: Point \by_value\, k: I32 box)
use @address[USize](p: Pointer[None] tag)
use @address_variadic[USize](p: Pointer[None] tag, ...)
use @pony_exitcode[None](code: I32)

type I64Alias is (I64 ref | I64 val)

struct Point
  var x: F64 = 1
  var y: F64 = 2

// C must get the number when an argument is a union of one number type, and
// the address when a USize is given to a Pointer[None] parameter. The exit code
// is 1 if every check passes. Otherwise, it's the number of a failed check.
actor Main
  var _result: I32 = 1

  new create(env: Env) =>
    let i64: (I64 ref | I64 val) = I64(-5)
    let i32: (I32 ref | I32 val) = I32(-5)
    let u8: (U8 ref | U8 val) = U8(5)
    let f32: (F32 ref | F32 val) = F32(1.5)
    let f64: (F64 ref | F64 val) = F64(1.5)
    let bool: (Bool ref | Bool val) = false
    let i64_alias: I64Alias = I64(-5)
    let point: Point = Point

    check(2, @union_i64(i64) == -4)
    check(3, @union_i32(i32) == -4)
    check(4, @union_u8(u8) == 6)
    check(5, @union_f32(f32) == 2.5)
    check(6, @union_f64(f64) == 2.5)
    check(7, @union_bool(bool))
    check(8, @union_i64(i64_alias) == -4)
    check(9, @union_variadic(i64, I32(10)) == 5)
    check(10, @union_by_value(point, f64) == 4.5)
    check(11, @union_by_value_i32(point, i32) == -2)
    check(12, @address(USize(77)) == 77)
    check(13, @address_variadic(USize(77), I32(10)) == 87)
    check(14, @union_second(U8(1), i64) == -4)
    @pony_exitcode(_result)

  fun ref check(number: I32, passed: Bool) =>
    if not passed then _result = number end
