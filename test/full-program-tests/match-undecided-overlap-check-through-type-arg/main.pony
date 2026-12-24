// GrowBare's method uses it with ever larger type arguments, so the check of
// whether a GrowBare is a LoopI stops before it decides.
// The type argument puts the two in one operand, where the first case's
// result rests on that check, and so does the second's.
primitive P1
class W[X]

interface LoopI
  fun f(): LoopI

class GrowBare[X]
  fun f(): GrowBare[W[X]] => GrowBare[W[X]]

primitive P
  fun f[A](x: (A | LoopI ref)): String =>
    match x
    | let l: LoopI ref => "LoopI"
    | let a: A! => "A"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[GrowBare[P1] val](recover val GrowBare[P1] end))
