// P gets eq() from Equatable, so a match case on the value P matches by type
// alone, and the match needs no else. Expects "P".
primitive P is Equatable[P]
  fun string(): String => "P"

primitive Q
  fun string(): String => "Q"

actor Main
  new create(env: Env) =>
    let x: (P | Q) = P
    let s = match x
    | P => "P"
    | let q: Q => q.string()
    end
    env.out.print(s)
