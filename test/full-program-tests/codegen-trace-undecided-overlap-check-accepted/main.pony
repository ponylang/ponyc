// The type arguments of G differ only in ^, so the program takes the fallback
// in tracing (takes_fallback in gentrace.c): the compiler chooses the trace for
// a class from what code can read out of the holder. A QQ held as an I can be
// read as box if it can't be a LoopI, and through the LoopI box member if it
// can. That check stops before it decides, because QQ's method uses it with
// ever larger type arguments, so the choice is an error although each answer
// accepts.
primitive P1
class W[X]

interface I
  fun o(): U32

interface Other
  fun z(): None

interface LoopI
  fun f(): LoopI

class QQ[X]
  fun f(): QQ[W[X]] => QQ[W[X]]
  fun o(): U32 => 1

class G[X]
  new create() => None

class Holder
  let h: (I ref | Other tag | LoopI box)
  new create() => h = QQ[P1]

actor Main
  new create(env: Env) =>
    take(recover iso Holder end)
    G[W[U8] iso]
    G[W[U8] iso^]

  be take(x: Holder iso) => None
