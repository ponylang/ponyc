// D[Cell[String iso]] would be an I, but the program doesn't use it. It uses only
// D[Cell[String iso^]], whose f has no default argument. So no D is the receiver
// of the call on the I, and the program compiles. Uses makes the compiler look
// at types that differ only in a `^`.

class Cell[A: Any #any]

class Uses[A: Any #any]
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
    Uses[String iso]
    Uses[String iso^]
    let i: I = Other
    env.out.print(i.f().string())
    env.out.print(D[Cell[String iso^] ref].f(1).string())
