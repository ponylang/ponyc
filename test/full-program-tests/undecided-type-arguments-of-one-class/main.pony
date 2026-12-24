// Source and Feed each lead to larger types at each step, so ponyc can't decide
// whether K[Source[U8]] and K[Feed[U8]] are the same type. The program uses
// both, and a match on one could skip a value of the other.
class Wrap[A]

interface Source[A]
  fun next(): Source[Wrap[A]]

interface Feed[A]
  fun next(): Feed[Wrap[A]]

class K[A]

actor Main
  new create(env: Env) =>
    let any: Any ref = K[Source[U8]]
    match any
    | let k: K[Source[U8]] => env.out.print("source")
    | let k: K[Feed[U8]] => env.out.print("feed")
    end
    let other: Any ref = K[Feed[U8]]
