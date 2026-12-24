// box->U8 val is U8 val, so with A and B both U8, the operand is a
// Pair[U8, U8] and so is the pattern.
class Pair[X, Y]

primitive P
  fun f[A: Any val, B: Any val](x: (Pair[A, box->A] | None)): String =>
    match x
    | let y: Pair[box->B, B] => "matched"
    else
      "no match"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[U8, U8](Pair[U8, U8]))
