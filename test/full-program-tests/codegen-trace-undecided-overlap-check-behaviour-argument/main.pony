// G is used with types that ponyc can't compare (Two and Three below), so the
// program takes the fallback in tracing: the compiler chooses the trace for a
// class from what code can read out of the holder. Here that choice, for the
// argument of a behaviour, rests on whether a LoopI can be a GrowBare[P1], and
// that check stops before it decides: GrowBare's method uses it with ever
// larger type arguments. No match is needed for the error.
primitive P1
class W[X]

interface LoopI
  fun f(): LoopI

class GrowBare[X]
  fun f(): GrowBare[W[X]] => GrowBare[W[X]]

class G[X]
  new create() => None

actor Main
  new create(env: Env) =>
    take(GrowBare[P1])
    G[Two]
    G[Mid]
    G[Three]

  be take(x: (GrowBare[P1] tag | LoopI val)) => None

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
