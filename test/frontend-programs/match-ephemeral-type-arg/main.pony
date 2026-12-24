// Wrap[String iso^] and Wrap[String iso] have one type descriptor, so a match
// can't tell them apart.
class Wrap[X]
  new create() => None

primitive P
  fun f(x: (Wrap[String iso^] | None)): String =>
    match x
    | let y: Wrap[String iso] => "matched"
    else
      "no match"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f(Wrap[String iso^]))
