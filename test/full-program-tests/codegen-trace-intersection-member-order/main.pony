// The two holders differ only in the order of an intersection's members. A
// value of the intersection has both types, so code can read it as a T even
// where the check against LoopI stops before it decides. The order must not
// change that: both holders compile. G is used with types that ponyc can't
// compare (Two and Three below), which makes the compiler choose each member's
// trace from what code can read out of the holder.
primitive P1
class W[X]

interface LoopI
  fun f(): LoopI

trait T
trait U
trait V

class C is (T & LoopI)
  fun f(): LoopI => C

class D is V

class GrowBare[A] is (T & U)
  fun f(): GrowBare[W[A]] => GrowBare[W[A]]

class G[A]
  new create() => None

type A1 is ((T ref & LoopI ref) | V tag | U ref)
type A2 is ((LoopI ref & T ref) | V tag | U ref)

class Holder
  let a: A1
  let b: A2

  new create(a': A1, b': A2) =>
    a = a'
    b = b'

actor Main
  new create(env: Env) =>
    take(recover iso Holder(C, C) end)
    take(recover iso Holder(D, D) end)
    take(recover iso Holder(GrowBare[P1], GrowBare[P1]) end)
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
