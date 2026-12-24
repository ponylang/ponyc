// GrowBare's method uses it with ever larger type arguments, so the check of
// whether a GrowBare is a LoopI stops before it decides.
// The expression pass accepts the case for a test at run time. That test can
// miss a GrowBare, although every GrowBare is a LoopI, so code generation
// reports an error.
primitive P1
class W[X]

interface LoopI
  fun f(): LoopI

class GrowBare[X]
  fun f(): GrowBare[W[X]] => GrowBare[W[X]]

actor Main
  new create(env: Env) =>
    env.out.print(f(GrowBare[P1]))

  fun f(x: (GrowBare[P1] ref | None)): String =>
    match x
    | let l: LoopI ref => "LoopI"
    else
      "else"
    end
