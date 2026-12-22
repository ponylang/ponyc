trait T
  fun @f(a: U8, b: U32): Any val

class val C is T
  fun @f(a: U8, b: U32): (C val, U8) => (C, a + b.u8())

class val D is T
  fun @f(a: U8, b: U32): U64 => 3

actor Main
  // Don't reorder these calls. In this order the compiler reaches `T.f` before
  // it reaches `C.f`'s result type, which is the case this program tests.
  new create(env: Env) =>
    go(env, (C, 7))
    let d: T val = D
    d.f(1, 2)

  fun go(env: Env, p: (C val, U8)) =>
    let c: T val = p._1
    match c.f(3, 4)
    | (let x: C val, let n: U8) => env.out.print("tuple " + n.string())
    else
      env.out.print("wrong")
    end
