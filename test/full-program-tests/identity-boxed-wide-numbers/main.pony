use @pony_exitcode[None](code: I32)

// When a number's alignment is larger than a pointer's, there is padding
// between the descriptor of its box and the number. That's so for a 128-bit
// integer, and on some 32-bit targets for a 64-bit number.
actor Main
  new create(env: Env) =>
    if not wide_64(env.args.size().u64()) then return end

    // The values differ only in the high half, only in the low half, or not.
    let n = env.args.size().u128()
    let a: (U128 | None) = n << 100
    let high: (U128 | None) = n << 101
    let low: (U128 | None) = (n << 100) + 1
    let same: (U128 | None) = n << 100

    if (a is high) or (a is low) or (a isnt same) then return end

    let i: Any val = n.i128() << 90
    let i_high: Any val = n.i128() << 91
    let i_same: Any val = n.i128() << 90

    if (i is i_high) or (i isnt i_same) then return end

    // The same bits in another type.
    let u: Any val = n << 90
    if (u is i) or (i is u) then return end

    @pony_exitcode(1)

  fun wide_64(n: U64): Bool =>
    let a: (U64 | None) = n << 40
    let high: (U64 | None) = n << 41
    let low: (U64 | None) = (n << 40) + 1
    let same: (U64 | None) = n << 40
    let i: Any val = n.i64() << 40
    let i_high: Any val = n.i64() << 41
    let i_same: Any val = n.i64() << 40
    let f: Any val = n.f64()
    let f_high: Any val = (n + 1).f64()
    let f_same: Any val = n.f64()

    (a isnt high) and (a isnt low) and (a is same) and
      (i isnt i_high) and (i is i_same) and (a isnt i) and
      (f isnt f_high) and (f is f_same)
