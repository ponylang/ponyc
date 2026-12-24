// With A as C iso^, the pattern has the type C iso^, which a pattern can't
// have. Without the error, the match would take the else branch for a C.
class C

primitive P
  fun f[A](make: {(): (A^ | None)} val): String =>
    match make()
    | let a: A => "some"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[C iso^]({(): (C iso^ | None) => recover iso C end }))
