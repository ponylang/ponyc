// x as A^ is a match with a pattern of type A, which is C iso^ here. A pattern
// can't have such a type. Without the error, the `as` would raise an error for
// a C.
class C

primitive P
  fun f[A](make: {(): (A^ | None)} val): String =>
    try
      let a = make() as A^
      "A"
    else
      "not an A"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[C iso^]({(): (C iso^ | None) => recover iso C end }))
