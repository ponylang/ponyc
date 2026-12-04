// A tuple whose elements are all subtypes of `Any` still goes into `Any` and
// matches back out.
actor Main
  new create(env: Env) =>
    let a: Any val = (U32(1), "x", (None, U8(2)))
    match a
    | (let x: U32, let s: String, (None, let y: U8)) =>
      env.out.print(x.string() + " " + s + " " + y.string())
    else
      env.out.print("no match")
    end
