// Each element is compatible with Any val, so the intersection is a valid type,
// and it holds the same values as the tuple.

actor Main
  new create(env: Env) =>
    let t: (USize, USize) = (1, 2)
    let x: ((USize, USize) & Any val) = t
    let back: (USize, USize) = x
    if (back._1 != 1) or (back._2 != 2) then
      env.exitcode(1)
    end
