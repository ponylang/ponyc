// The first case takes every value of A here, but only element by element: A
// isn't a subtype of the capture's type. The check for the values that a case
// leaves goes by whole types, so the second case still counts as reachable.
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
