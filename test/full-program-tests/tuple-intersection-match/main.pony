use @pony_exitcode[None](code: I32)

// A tuple is a subtype of an empty interface when each element is, so a value
// of Any val can hold one, and a pattern of (Any val & Marker val) matches it.

interface Marker

actor Main
  new create(env: Env) =>
    @pony_exitcode(2)
    let a: Any val = (U8(1), U8(2))
    match a
    | let y: (Any val & Marker val) =>
      match y
      | (let t1: U8, let t2: U8) =>
        @pony_exitcode(if (t1 == 1) and (t2 == 2) then 0 else 1 end)
      else
        @pony_exitcode(3)
      end
    end
