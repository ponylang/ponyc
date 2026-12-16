use @pony_exitcode[None](code: I32)

// A bare element of a boxed tuple is never the same as a tuple at the same
// index of another tuple. Each check sets one bit of the exit code.

type _Boxed is ((@{(): I32}, U8) | ((U8, U8), U8) | None)

actor Main
  new create(env: Env) =>
    let f: @{(): I32} = @{(): I32 => 1}
    let nested: ((U8, U8), U8) = ((1, 2), 1)
    let bf: _Boxed = (f, U8(1))
    let bnested: _Boxed = nested
    var code: I32 = 0

    if (nested isnt bf) and (bf isnt nested) then code = code or 1 end
    if (bnested isnt bf) and (bf isnt bnested) then code = code or 2 end
    if nested is bnested then code = code or 4 end

    @pony_exitcode(code)
