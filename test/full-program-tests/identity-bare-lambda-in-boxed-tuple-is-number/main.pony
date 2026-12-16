use "lib:identity-bare-lambda-in-boxed-tuple-is-number-additional"

use @identitytest_null_fn[@{(): I32}]()
use @pony_exitcode[None](code: I32)

// A bare element of a boxed tuple is never the same as a number at the same
// index of another tuple. The bare element holds a null address, so code that
// reads through the address crashes the program. Each check sets one bit of
// the exit code.

type _Boxed is ((@{(): I32}, U8) | (U64, U8) | None)

actor Main
  new create(env: Env) =>
    let number: (U64, U8) = (1, 1)
    let bnumber: _Boxed = number
    let bnumber': _Boxed = number
    let bnull: _Boxed = (@identitytest_null_fn(), U8(1))
    let bnull': _Boxed = (@identitytest_null_fn(), U8(1))
    var code: I32 = 0

    if (number isnt bnull) and (bnull isnt number) then code = code or 1 end
    if (bnumber isnt bnull) and (bnull isnt bnumber) then code = code or 2 end
    // Two numbers, and two bare elements, still compare by value and by
    // address.
    if (bnumber is bnumber') and (bnull is bnull') then code = code or 4 end

    @pony_exitcode(code)
