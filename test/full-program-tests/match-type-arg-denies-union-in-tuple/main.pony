// A tuple in an Any iso^ can hold two different objects, such as a C and a D,
// or one object twice. The pattern can bind a C ref next to a D ref, but not
// next to a C val, which could be the same object. So the case isn't safe, and
// it can't be left out: without the error, the match would take the else
// branch for a C and a D.
class C
class D

primitive P
  fun f[A](x: A): String =>
    match consume x
    | (let a: C ref, let b: (C val | D ref)) => "taken"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    let t: Any iso = (recover C end, recover D end)
    env.out.print(P.f[Any iso](consume t))
