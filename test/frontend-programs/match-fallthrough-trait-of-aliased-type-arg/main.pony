// C[String iso^] provides T[String iso], because the ! changes the iso^ to an
// iso. So the match can take an iso from an operand that isn't ephemeral.
trait T[Z]

class C[Q: Any #any] is T[Q!]
  new iso create() => None

primitive P
  fun f[A: C[String iso^] iso](x: A!) =>
    match consume x
    | let y: T[String iso] iso => None
    end

actor Main
  new create(env: Env) => None
