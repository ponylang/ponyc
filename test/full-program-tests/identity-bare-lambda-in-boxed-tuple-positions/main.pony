use "lib:identity-bare-lambda-in-boxed-tuple-positions-additional"

use @identitytest_position_fn_as_pointer[Pointer[None]](fn: @{(): I32})
use @pony_exitcode[None](code: I32)

// A bare element of a boxed tuple is the same as another bare element at the
// same address, and as nothing else. Here the bare element is in a tuple that
// is itself an element, or it isn't the first element, or the two tuples have
// different element counts. Each check sets one bit of the exit code.

type _Nested is
  ( ((@{(): I32}, U8), U8)
  | ((Pointer[None], U8), U8)
  | ((Any val, U8), U8)
  | None )

type _Triple is
  ( (U8, @{(): I32}, @{(): I32})
  | (U8, U64, @{(): I32})
  | (@{(): I32}, U8)
  | None )

type _Deep is
  ( (((@{(): I32}, U8), U8), U8)
  | (((Pointer[None], U8), U8), U8)
  | None )

type _TupleOrBare is
  ( ((U8, U8), U8)
  | (@{(): I32}, U8)
  | None )

actor Main
  new create(env: Env) =>
    let f: @{(): I32} = @{(): I32 => 1}
    let g: @{(): I32} = @{(): I32 => 2}
    let p: Pointer[None] = @identitytest_position_fn_as_pointer(f)
    var code: I32 = 0

    let nf: _Nested = ((f, U8(1)), U8(1))
    let nf': _Nested = ((f, U8(1)), U8(1))
    let ng: _Nested = ((g, U8(1)), U8(1))
    if (nf is nf') and (nf isnt ng) then code = code or 1 end

    let np: _Nested = ((p, U8(1)), U8(1))
    let inner: (Any val, U8) = ((U8(1), U8(2)), 1)
    let ns: _Nested = (inner, U8(1))
    if (np isnt nf) and (nf isnt np) and (ns isnt nf) and (nf isnt ns) then
      code = code or 2
    end

    // Bare elements that aren't the first element.
    let tf: _Triple = (U8(1), f, g)
    let tf': _Triple = (U8(1), f, g)
    let second: _Triple = (U8(1), g, g)
    let third: _Triple = (U8(1), f, f)
    if (tf is tf') and (tf isnt second) and (tf isnt third) then
      code = code or 4
    end

    // A number in the place of the bare element, and a tuple with a different
    // element count.
    let tn: _Triple = (U8(1), U64(1), g)
    let tn': _Triple = (U8(1), U64(1), g)
    let pair: _Triple = (f, U8(1))
    if
      (tn is tn') and (tn isnt tf) and (tf isnt tn) and (pair isnt tf) and
        (tf isnt pair)
    then
      code = code or 8
    end

    let df: _Deep = (((f, U8(1)), U8(1)), U8(1))
    let df': _Deep = (((f, U8(1)), U8(1)), U8(1))
    let dp: _Deep = (((p, U8(1)), U8(1)), U8(1))
    if (df is df') and (df isnt dp) and (dp isnt df) then code = code or 16 end

    // A tuple in the place of the bare element.
    let tt: _TupleOrBare = ((U8(1), U8(2)), U8(3))
    let tt': _TupleOrBare = ((U8(1), U8(2)), U8(3))
    let tb: _TupleOrBare = (f, U8(3))
    if (tt is tt') and (tt isnt tb) and (tb isnt tt) then code = code or 32 end

    @pony_exitcode(code)
