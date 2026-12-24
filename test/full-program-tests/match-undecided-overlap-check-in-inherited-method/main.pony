// C1 and C2 each have a copy of T's method. The error in it is reported once
// for its place in the source.
primitive P1
class W[X]

interface LoopI
  fun f(): LoopI

class GrowBare[X]
  fun f(): GrowBare[W[X]] => GrowBare[W[X]]

trait T
  fun g(x: (GrowBare[P1] ref | None)): String =>
    match x
    | let l: LoopI ref => "LoopI"
    else
      "else"
    end

class C1 is T
class C2 is T

actor Main
  new create(env: Env) =>
    env.out.print(C1.g(None))
    env.out.print(C2.g(None))
