// A Wrap[String iso^] is never a Wrap[String iso].
class Wrap[X: #any*]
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
