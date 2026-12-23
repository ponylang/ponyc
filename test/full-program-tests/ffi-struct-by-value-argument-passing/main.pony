use "lib:ffi-struct-by-value-argument-passing-additional"

use @structs_after_eight_doubles[F64](a: F64, b: F64, c: F64, d: F64, e: F64,
  f: F64, g: F64, h: F64, x: Single \by_value\, y: Pair \by_value\)
use @struct_and_small_integers[I32](s: Whole \by_value\, a: I8, b: I16)
use @pony_exitcode[None](code: I32)

struct Single
  var value: F32 = 0

struct Pair
  var a: F32 = 0
  var b: F32 = 0

struct Whole
  var value: I32 = 0

// The exit code is 1 if every check passes. Otherwise, it's the number of a
// failed check.
actor Main
  var _result: I32 = 1

  new create(env: Env) =>
    let x: Single ref = Single
    x.value = 3
    let y: Pair ref = Pair
    y.a = 4
    y.b = 5
    check(2, @structs_after_eight_doubles(1, 2, 3, 4, 5, 6, 7, 8, x, y)
      == 30405)

    let s: Whole ref = Whole
    s.value = 5
    check(3, @struct_and_small_integers(s, -1, -1) == -1005)

    @pony_exitcode(_result)

  fun ref check(number: I32, passed: Bool) =>
    if not passed then _result = number end
