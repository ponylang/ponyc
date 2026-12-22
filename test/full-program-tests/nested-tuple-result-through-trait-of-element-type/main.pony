trait T
  fun f(): Any val

class val C is T
  fun f(): (U16, (C val, U8)) => (1, (C, 7))

class val D is T
  fun f(): U64 => 3

actor Main
  // Don't reorder these calls. In this order the compiler reaches `T.f` before
  // it reaches `C.f`'s result type, which is the case this program tests.
  new create(env: Env) =>
    go(env, (1, (C, 7)))
    let d: T val = D
    d.f()

  fun go(env: Env, p: (U16, (C val, U8))) =>
    let c: T val = p._2._1
    match c.f()
    | (let m: U16, (let x: C val, let n: U8)) =>
      env.out.print("tuple " + m.string() + " " + n.string())
    else
      env.out.print("wrong")
    end
