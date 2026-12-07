use "lib:c-callback-from-box-method-additional"

use @codegentest_ccallback[I32](self: Callback box, cb: Pointer[None],
  value: I32)
use @pony_exitcode[None](code: I32)

class Callback
  fun apply(value: I32): I32 =>
    value * 2

  // In a box method, `this` and its fields have types that view through
  // `this`.
  fun call(value: I32): I32 =>
    @codegentest_ccallback(this, addressof this.apply, value)

actor Main
  new create(env: Env) =>
    @pony_exitcode(Callback.call(3))
