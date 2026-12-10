use @pony_exitcode[None](code: I32)

type Inner is ((U8, U8) | (U16, U16))
type Mid is (Inner | (I32, I32))

actor Main
  new create(env: Env) =>
    let x: (Inner | (I32, I32)) = (U16(3), U16(4))
    (let a, let b) = x
    let y: (U32, Mid) = (U32(1), (U8(5), U8(6)))
    (let c, (let d, let e)) = y

    var ok = false
    match (a, b)
    | (let a': U16, let b': U16) => ok = (a' == 3) and (b' == 4)
    end
    match (d, e)
    | (let d': U8, let e': U8) =>
      ok = ok and (c == 1) and (d' == 5) and (e' == 6)
    else
      ok = false
    end
    if ok then @pony_exitcode(1) end
