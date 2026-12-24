// A capture of a whole tuple type whose first element is a recursive alias.
class Box[A]

type R is Box[(R | None)]
type T is (R, U8)

actor Main
  new create(env: Env) =>
    env.out.print(f((Box[(R | None)], 1)))
    env.out.print(f(None))

  fun f(x: (T | None)): String =>
    match x
    | let t: T => "matched"
    else
      "else"
    end
