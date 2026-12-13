use @pony_exitcode[None](code: I32)

// A tuple is a subtype of Any val when each element is, so a value of Any val
// can hold one, and a pattern of ((U8, U8) & Any val) matches it.

actor Main
  new create(env: Env) =>
    let a: Any val = (U8(1), U8(2))
    match a
    | let y: ((U8, U8) & Any val) =>
      let t: (U8, U8) = y
      @pony_exitcode(if (t._1 == 1) and (t._2 == 2) then 0 else 1 end)
    else
      @pony_exitcode(2)
    end
