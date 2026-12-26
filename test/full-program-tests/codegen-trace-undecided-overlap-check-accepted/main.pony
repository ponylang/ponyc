// G is used with types that ponyc can't compare (Two and Three below), so the
// program takes the fallback in tracing: the compiler chooses the trace for a
// class from what code can read out of the holder. A QQ held as an I can be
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
