// The compiler can't decide whether QQ[P1] to QQ[P4] provide LoopI. The error
// for Holder names one of them, always the same.
class W[X]
primitive P1
primitive P2
primitive P3
primitive P4

interface I
  fun o(): U32

interface LoopI
  fun f(): LoopI

class QQ[X]
  fun f(): QQ[W[X]] => QQ[W[X]]
  fun o(): U32 => 1

class G[X]
  new create() => None

class Holder
  let h: (I ref | LoopI tag)
  new create(h': (I ref | LoopI tag)) => h = h'

actor Main
  new create(env: Env) =>
    take(recover iso Holder(QQ[P1]) end)
    take(recover iso Holder(QQ[P2]) end)
    take(recover iso Holder(QQ[P3]) end)
    take(recover iso Holder(QQ[P4]) end)
    G[Two]
    G[Mid]
    G[Three]

  be take(x: Holder iso) => None

// Two and Three are one type, but comparing them takes ponyc too many steps. It
// can compare each with Mid. A generic type with all three as its type argument
// makes the program take the fallback in tracing (takes_fallback in
// gentrace.c).
interface Mid
  fun turn(): Mid
  fun swap(): Mid

interface R5[V0, V1, V2, V3, V4]
  fun turn(): R5[V1, V2, V3, V4, V0]
  fun swap(): R5[V1, V0, V2, V3, V4]

interface R3[V0, V1, V2]
  fun turn(): R3[V1, V2, V0]
  fun swap(): R3[V1, V0, V2]

type Two is R5[U8, U16, U32, U64, U128]
type Three is R3[U8, U16, U32]
