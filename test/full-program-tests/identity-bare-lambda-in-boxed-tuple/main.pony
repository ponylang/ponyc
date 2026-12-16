use "lib:identity-bare-lambda-in-boxed-tuple-additional"

use @identitytest_fn_as_pointer[Pointer[None]](fn: @{(): I32})
use @pony_exitcode[None](code: I32)

// A bare element of a boxed tuple is the same as another bare element at the
// same address, and as nothing else. Each check sets one bit of the exit code.

type _Boxed is
  ( (@{(): I32}, U8)
  | (Pointer[None], U8)
  | (U64, U8)
  | (Any val, U8)
  | None )

actor Main
  new create(env: Env) =>
    let f: @{(): I32} = @{(): I32 => 1}
    let g: @{(): I32} = @{(): I32 => 2}
    let lit = @{(): I32 => 3}
    let lit': @{(): I32} = lit
    var code: I32 = 0

    let bf: _Boxed = (f, U8(1))
    let bf': _Boxed = (f, U8(1))
    let bg: _Boxed = (g, U8(1))
    if (bf is bf') and (bf isnt bg) then code = code or 1 end

    // An element with a literal's own type against one with a bare lambda
    // type.
    let blit: _Boxed = (lit, U8(1))
    let blit': _Boxed = (lit', U8(1))
    if (blit is blit') and (blit' is blit) and (blit isnt bf) and (bf isnt blit)
    then
      code = code or 2
    end

    // A pointer that holds the address of `f` or of `lit` is never the same
    // as the bare element.
    let p: Pointer[None] = @identitytest_fn_as_pointer(f)
    let q: Pointer[None] = @identitytest_fn_as_pointer(lit')
    let up: (Pointer[None], U8) = (p, 1)
    let bp: _Boxed = up
    let bq: _Boxed = (q, U8(1))
    if
      ((digestof p) == (digestof f)) and ((digestof q) == (digestof lit')) and
        (bp isnt bf) and (bf isnt bp) and (bq isnt blit) and (blit isnt bq) and
        (up isnt bf) and (bf isnt up)
    then
      code = code or 4
    end

    // A number is never the same as a bare element.
    let un: (U64, U8) = (1, 1)
    let bn: _Boxed = un
    if
      (bn isnt bf) and (bf isnt bn) and (un isnt bf) and (bf isnt un) and
        (bn isnt blit) and (blit isnt bn)
    then
      code = code or 8
    end

    // In a program that has tuples with a bare element, elements that aren't
    // bare compare by object or by address.
    let s: (Any val, U8) = ("s", 1)
    let bs: _Boxed = s
    let bs': _Boxed = s
    let bp': _Boxed = (p, U8(1))
    if (bs is bs') and (bs isnt bf) and (bf isnt bs) and (bp is bp') then
      code = code or 16
    end

    @pony_exitcode(code)
