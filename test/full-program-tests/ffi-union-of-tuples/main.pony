// C gets a union of tuples as a pointer to a boxed tuple, also if Pony stores
// the union in place.

use @union_second[U64](t: ((C ref, U64, U64) | (C val, U64, U64)))
use @union_same[((C ref, U64, U64) | (C val, U64, U64))](
  t: ((C ref, U64, U64) | (C val, U64, U64)))
use @union_variadic[U64](count: I32, ...)

class C
  let n: U64
  new create(n': U64) => n = n'

actor Main
  new create(env: Env) =>
    let t: ((C ref, U64, U64) | (C val, U64, U64)) = (C(3), 11, 22)
    env.out.print(@union_second(t).string())
    env.out.print(@union_variadic(I32(1), t).string())
    match @union_same(t)
    | (let c: C box, let a: U64, let b: U64) =>
      env.out.print(c.n.string() + " " + a.string() + " " + b.string())
    end
    let u: ((C ref, U64, U64) | (C val, U64, U64)) =
      (recover val C(4) end, 5, 6)
    match @union_same(u)
    | (let c: C box, let a: U64, let b: U64) =>
      env.out.print(c.n.string() + " " + a.string() + " " + b.string())
    end
