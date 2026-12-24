// With A as U8, a Box[A] is a T[U8] and an I[U8], so the pattern can match
// either operand.
trait T[X]
interface I[X]
  fun get(): X

class Box[X: Any val] is T[X]
  let _x: X
  new create(x: X) => _x = x
  fun get(): X => _x

primitive P
  fun f[A: Any val](x: (T[U8] | None)): String =>
    match x
    | let y: Box[A] => "matched"
    else
      "no match"
    end

  fun g[A: Any val](x: (I[U8] | None)): String =>
    match x
    | let y: Box[A] => "matched"
    else
      "no match"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[U8](Box[U8](1)))
    env.out.print(P.g[U8](Box[U8](1)))
