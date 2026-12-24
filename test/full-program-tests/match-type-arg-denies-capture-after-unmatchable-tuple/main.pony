// The first case has the type of every tuple, but its layout is not the
// layout of A: with A as this union, the match can't make the capture, and the
// case never matches. So it takes no value, and the second case is reachable.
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
