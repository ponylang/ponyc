// C[String iso^] provides T[String iso], because `!` changes `iso^` to `iso`.
// Matching `A!` against `T[String iso] iso` is rejected because `iso!` is not
// a subcap of `iso^`.
trait T[Z]

class C[Q: Any #any*] is T[Q!]
  new iso create() => None

primitive P
  fun f[A: C[String iso^] iso](x: A!) =>
    match consume x
    | let y: T[String iso] iso => None
    end

actor Main
  new create(env: Env) => None
