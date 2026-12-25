// The first case takes only a None. So the second case can get a C, and a match
// can't find out whether a C is a val or a ref.
class C

actor Main
  new create(env: Env) =>
    let u: ((C val | C ref | None), Bool) = (C, true)
    env.out.print(P.f[((C val | C ref | None), Bool)]((1, u)))

primitive P
  fun f[A](x: (U32, A)): String =>
    match x
    | (let a: U32, (let p: None, let y: Bool)) => "first"
    | (let a: U32, (let q: C ref, let z: Bool)) => "second"
    else
      "else"
    end
