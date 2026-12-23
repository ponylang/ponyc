use "lib:ffi-struct-by-value-different-signedness-additional"
use "other"

use @widen_with_struct_i8[I32](s: Whole \by_value\, value: I8)
use @widen_with_struct_u8[I32](s: Whole \by_value\, value: I8)
use @narrow_with_struct_i8[I8](s: Whole \by_value\, value: I32)
use @narrow_with_struct_u8[I8](s: Whole \by_value\, value: I32)
use @pony_exitcode[None](code: I32)

struct Whole
  var value: I32 = 0

// This package and the other one each call every C function, with different
// signedness. An argument must have the right value if its declaration is
// right. The two calls without a check are needed, because only a declaration
// that a call uses can affect the other package. A result must be the C
// function's 8 bits read as the declared type, even if that type has the wrong
// signedness. The exit code is 1 if every check passes. Otherwise, it's the
// number of a failed check.
actor Main
  var _result: I32 = 1

  new create(env: Env) =>
    let s: Whole ref = Whole

    check(2, @widen_with_struct_i8(s, -1) == -1)
    @widen_with_struct_u8(s, 1)

    check(3, Other.widen_u8(255) == 255)
    Other.widen_i8(1)

    check(4, @narrow_with_struct_i8(s, 200) == -56)
    check(5, @narrow_with_struct_u8(s, 200) == -56)
    check(6, Other.narrow_i8(200) == 200)
    check(7, Other.narrow_u8(200) == 200)

    @pony_exitcode(_result)

  fun ref check(number: I32, passed: Bool) =>
    if not passed then _result = number end
