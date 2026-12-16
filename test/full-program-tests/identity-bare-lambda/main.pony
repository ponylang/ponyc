use @pony_exitcode[None](code: I32)

// Two bare values are the same when they hold the same function address. The
// bare values here are bare lambda literals. Each check sets one bit of the
// exit code.

actor Main
  new create(env: Env) =>
    let f: @{(): I32} = @{(): I32 => 1}
    let f': @{(): I32} = f
    let g: @{(): I32} = @{(): I32 => 2}
    var code: I32 = 0

    // `lit` has the literal's own type, and `lit'` has a bare lambda type.
    let lit = @{(): I32 => 3}
    let lit': @{(): I32} = lit
    if (f is f') and (f isnt g) and (lit is lit') and (lit isnt f) then
      code = code or 1
    end

    let t: (@{(): I32}, U8) = (f, 1)
    let u: (@{(): I32}, U8) = (f', 1)
    let v: (@{(): I32}, U8) = (g, 1)
    if (t is u) and (t isnt v) then code = code or 2 end

    // In a boxed tuple.
    let bt: ((@{(): I32}, U8) | None) = t
    let bu: ((@{(): I32}, U8) | None) = u
    let bv: ((@{(): I32}, U8) | None) = v
    if (bt is bu) and (bt isnt bv) and (bt is t) then code = code or 4 end

    // Tuples whose elements have the types of two literals.
    let other = @{(): I32 => 4}
    let lt = (lit, U8(1))
    let ot = (other, U8(1))
    if (lt is (lit, U8(1))) and (lt isnt ot) then code = code or 8 end

    // A boxed tuple whose element has a literal's type, against one whose
    // element has a bare lambda type.
    let blt: ((@{(): I32}, U8) | None) = lt
    let blt': ((@{(): I32}, U8) | None) = (lit', U8(1))
    if (blt is blt') and (blt' is blt) and (blt isnt bt) then
      code = code or 16
    end

    // A bare value is never the same as an object in the same element of a
    // boxed tuple.
    let nt: (Any val, U8) = (None, 1)
    let bnt: ((Any val, U8) | None) = nt
    if (bt isnt bnt) and (bnt isnt bt) then code = code or 32 end

    @pony_exitcode(code)
