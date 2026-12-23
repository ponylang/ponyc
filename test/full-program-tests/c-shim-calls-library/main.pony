use "lib:c-shim-calls-library-additional"

use @shim_widen_i8[I32](value: I32)
use @shim_widen_u16[I32](value: I32)
use @shim_result_i8[I32](value: I32)
use @shim_result_u16[I32](value: I32)
use @pony_exitcode[None](code: I32)

// The exit code is 1 if every check passes. Otherwise, it's the number of a
// failed check.
actor Main
  var _result: I32 = 1

  new create(env: Env) =>
    check(2, @shim_widen_i8(511) == -1)
    check(3, @shim_widen_u16(65537) == 1)
    check(4, @shim_result_i8(511) == -1)
    check(5, @shim_result_u16(65537) == 1)

    @pony_exitcode(_result)

  fun ref check(number: I32, passed: Bool) =>
    if not passed then _result = number end
