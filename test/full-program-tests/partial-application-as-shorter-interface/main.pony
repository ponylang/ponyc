// The lambda of c~g() passes the omission of b on.
class C
  new create() => None
  fun g(a: U8, b: U8 = 1): U8 => a + b

actor Main
  new create(env: Env) =>
    let c = C
    let q: {(U8): U8} = c~g()
    env.out.print(q(2).string())
