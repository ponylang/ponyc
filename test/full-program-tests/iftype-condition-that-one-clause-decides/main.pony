// Whether GrowBare[U8] is a subtype of LoopI has no answer, because GrowBare's
// type argument grows each time that its method is compared with LoopI's. The
// other clause of each condition decides which method runs.
class W[X]

interface LoopI
  fun f(): LoopI

interface Has
  fun has(): U8

interface Lacks
  fun lacks(): U8

class GrowBare[X]
  fun f(): GrowBare[W[X]] => GrowBare[W[X]]
  fun has(): U8 => 1

actor Main
  new create(env: Env) =>
    env.out.print("and, second is false: " + and_second[GrowBare[U8]]())
    env.out.print("and, first is false: " + and_first[GrowBare[U8]]())
    env.out.print("or, second is true: " + or_second[GrowBare[U8]]())
    env.out.print("or, first is true: " + or_first[GrowBare[U8]]())

  fun and_second[A](): String iftype A <: LoopI and A <: Lacks => "holds"
  fun and_second[A](): String => "doesn't hold"
  fun and_first[A](): String iftype A <: Lacks and A <: LoopI => "holds"
  fun and_first[A](): String => "doesn't hold"
  fun or_second[A](): String iftype A <: LoopI or A <: Has => "holds"
  fun or_second[A](): String => "doesn't hold"
  fun or_first[A](): String iftype A <: Has or A <: LoopI => "holds"
  fun or_first[A](): String => "doesn't hold"
