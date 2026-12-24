// The cases for true and false together take every value, so no value reaches
// the third case.
class C

primitive P
  fun f[A](x: (Bool, (A | C ref))): String =>
    match x
    | (true, let t: C box) => "true"
    | (false, let t: C box) => "false"
    | (let b: Bool, let r: C ref) => "ref"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[C box]((false, C)))
    env.out.print(P.f[C box]((true, C)))
