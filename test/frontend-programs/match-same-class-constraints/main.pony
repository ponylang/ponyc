// A and B can both be Wrap[U8], so a Box[A] can be a Box[B]: the pattern
// can match, in a match and in an `as`.
class Wrap[X]
class Box[X]

primitive P
  fun f[X: Any val, Y: Any val, A: Wrap[X], B: Wrap[Y]](x: (Box[A] | None))
    : String
  =>
    match x
    | let y: Box[B] => "matched"
    else
      "no match"
    end

  fun g[X: Any val, Y: Any val, A: Wrap[X], B: Wrap[Y]](x: (Box[A] | None))
    : String
  =>
    try
      x as Box[B]
      "as matched"
    else
      "as failed"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[U8, U8, Wrap[U8], Wrap[U8]](Box[Wrap[U8]]))
    env.out.print(P.g[U8, U8, Wrap[U8], Wrap[U8]](Box[Wrap[U8]]))
