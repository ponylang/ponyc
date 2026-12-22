use @pony_exitcode[None](code: I32)

actor Main
  new create(env: Env) =>
    // The type of `t` keeps the literal from becoming a (U8, U8).
    let t: (Any val, U8) = (U8(0), 0)
    let a: ((Any val, U8) | None) = t
    let b: ((U8, U8) | None) = (0, 0)
    if a is b then
      @pony_exitcode(1)
    end
