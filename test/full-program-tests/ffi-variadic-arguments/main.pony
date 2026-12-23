use @check_arguments[I32](count: I32, ...)
use @check_first_arguments[I32](count: I32, ...)
use @check_stack_arguments[I32](count: I32, ...)
use @pony_exitcode[None](code: I32)

// C reads a `Bool` or an integer that's smaller than 32 bits after `...` as an
// `int`, and an `F32` as a `double`. The small integers here are cut from a
// bigger number. Every checked value depends on the number of program
// arguments, so the compiler can't compute them. The exit code is 1 if every
// value is right. Otherwise, it's 20, 40 or 60 plus the number that the C
// function returns.
actor Main
  new create(env: Env) =>
    let n = env.args.size()
    let big = n.u32() + 0x7FFFE // 0x7FFFF
    let float = n.f32() + 0.5 // 1.5

    let direct = @check_arguments(I32(0), big > 5, big.u8(), big.i8(),
      big.u16(), big.i16(), float, big, -big.i64(), float.f64() + 1)

    let first = @check_first_arguments(I32(0), float, big.u16(), big.i16())

    let stack = @check_stack_arguments(I32(8),
      I32(0), F64(0), I32(1), F64(1), I32(2), F64(2), I32(3), F64(3),
      I32(4), F64(4), I32(5), F64(5), I32(6), F64(6), I32(7), F64(7),
      big > 5, big.u8(), big.i8(), big.u16(), big.i16(), float, big,
      -big.i64(), float.f64() + 1)

    @pony_exitcode(
      if direct != 0 then 20 + direct
      elseif first != 0 then 40 + first
      elseif stack != 0 then 60 + stack
      else 1
      end)
