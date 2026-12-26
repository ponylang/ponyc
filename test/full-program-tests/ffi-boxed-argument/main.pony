use @boxed_any[Any val](x: Any val)
use @boxed_or_none[(I64 | None)](x: (I64 | None))
use @boxed_union[(I64 ref | I64 val)](x: (I64 ref | I64 val))
use @boxed_trait[Any val](x: Real[I64] val)
use @boxed_variadic[Any val](x: Any val, ...)
use @boxed_extra[Any val](x: I32, ...)
use @boxed_by_value[Any val](p: Point \by_value\, x: Any val)
use @pony_exitcode[None](code: I32)

struct Point
  var x: F64 = 1
  var y: F64 = 2

primitive Give[A: Any val]
  fun apply(x: A): Any val => @boxed_any(x)

// A call can't pass a tuple to C, but it can pass a value of a wider type that
// holds one.
primitive GiveWider[A: Any val]
  fun apply(x: A): Any val =>
    let wider: Any val = x
    @boxed_any(wider)

// When the parameter's type is an interface or a union, C must get the value
// that Pony uses for that type. C returns it, and Pony checks that it's still
// the same number or tuple. The exit code is 1 if every check passes.
// Otherwise, it's the number of a failed check.
actor Main
  var _result: I32 = 1

  new create(env: Env) =>
    let point: Point = Point

    check(2, is_i64(@boxed_any(I64(-5))))
    check(3, match @boxed_any(U8(5)) | let n: U8 => n == 5 else false end)
    check(4, match @boxed_any(F64(1.5)) | let n: F64 => n == 1.5 else false end)
    check(5, match @boxed_any(true) | let b: Bool => b else false end)
    check(6, is_i64(@boxed_or_none(I64(-5))))
    let same: I64 box = @boxed_union(I64(-5))
    check(7, same == -5)
    check(8, is_i64(@boxed_variadic(I64(-5), I32(10))))
    check(9, is_i64(@boxed_by_value(point, I64(-5))))
    check(10, is_i64(Give[I64](-5)))
    check(11,
      match GiveWider[(I64, U8)]((-5, 5))
      | (let a: I64, let b: U8) => (a == -5) and (b == 5)
      else false
      end)
    let big: U128 = (5 << 64) + 6
    check(12, match @boxed_any(big) | let n: U128 => n == big else false end)
    check(13, is_i64(@boxed_trait(I64(-5))))
    let extra: (I64 | None) = I64(-5)
    check(14, is_i64(@boxed_extra(I32(0), extra)))
    @pony_exitcode(_result)

  fun is_i64(x: Any val): Bool =>
    match x
    | let n: I64 => n == -5
    else false
    end

  fun ref check(number: I32, passed: Bool) =>
    if not passed then _result = number end
