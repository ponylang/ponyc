// The first case takes every value of A here, element by element. So the second
// case can't get a C val as a C ref, although A has both.
class C

actor Main
  new create(env: Env) =>
    let u: ((C val | C ref | None), Bool) = (C, true)
    env.out.print(P.f[((C val | C ref | None), Bool)]((1, u)))

primitive P
  fun f[A](x: (U32, A)): String =>
    match x
    | (let a: U32, let p: ((C tag, Bool) | (None, Bool))) => "first"
    | (let a: U32, (let q: C ref, let z: Bool)) => "second"
    else
      "else"
    end
