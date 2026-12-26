// D[Cell[String iso]] would be an I, but the program doesn't use it. It uses only
// D[Cell[String iso^]], whose f has no default argument. So no D is the receiver
// of the call on the I, and the program compiles. The three uses of Uses make
// the compiler check the default arguments of types that differ only in a ^.
// Two and Three are one type, but comparing them takes ponyc too many steps. It
// can compare each with Mid.

class Cell[A: Any #any*]

class Uses[A]
  new create() => None

interface I
  fun f(x: U8 = 1): U8

class Other
  new create() => None
  fun f(x: U8 = 2): U8 => x

class D[A: Any #any]
  new create() => None
  fun f(x: U8): U8 => x
  fun f(x: U8 = 7): U8 iftype A <: Cell[String iso] ref => x

actor Main
  new create(env: Env) =>
    Uses[Two]
    Uses[Mid]
    Uses[Three]
    let i: I = Other
    env.out.print(i.f().string())
    env.out.print(D[Cell[String iso^] ref].f(1).string())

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
