// The subtype check of GrowBare[P1] against LoopI stops at its guard for
// expansive cycles, so it proves nothing. The expression pass accepts the
// case for a test at run time, and code generation reports an error, because
// that test can miss a GrowBare[P1].
primitive P1
class W[X]

interface LoopI
  fun f(): LoopI

class GrowBare[X]
  fun f(): GrowBare[W[X]] => GrowBare[W[X]]

primitive P
  fun f(x: (LoopI | None)): String =>
    match x
    | let y: GrowBare[P1] => "matched"
    else
      "no match"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f(None))
