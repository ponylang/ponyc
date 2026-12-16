use "lib:identity-bare-lambda-is-tuple-additional"

use @identitytest_bare_for_tuple[@{(_Marker): I32}]()
use @pony_exitcode[None](code: I32)

// A bare value is never the same as a tuple. `f` has a bare lambda literal of
// its type in the program. `c` comes from C, and the parameter type keeps the
// program from having a literal of its type. Each check sets one bit of the
// exit code.

primitive _Marker

actor Main
  new create(env: Env) =>
    let f: @{(): I32} = @{(): I32 => 1}
    let c: @{(_Marker): I32} = @identitytest_bare_for_tuple()
    let pair: (U8, U8) = (1, 2)
    var code: I32 = 0

    if (f isnt pair) and (not (f is pair)) then code = code or 1 end
    if (pair isnt f) and (not (pair is f)) then code = code or 2 end
    if (c isnt pair) and (pair isnt c) then code = code or 4 end

    // As elements of tuples.
    let ft: (@{(): I32}, U8) = (f, 1)
    let nested: ((U8, U8), U8) = (pair, 1)
    if (ft isnt nested) and (nested isnt ft) then code = code or 8 end

    @pony_exitcode(code)
