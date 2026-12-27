// Methods with more parameters than the ones that the calls are checked
// against: partial, in a trait's own body, in a chain, with iftype
// specializations, and with a default argument that calls such a method.
interface Part
  fun f(): U32 ?

class P1
  new create() => None
  fun f(x: U32 = 1): U32 ? => if x == 0 then error else x end

class P2
  new create() => None
  fun f(x: U32 = 0): U32 ? => if x == 0 then error else x end

interface val Shown
  fun string(): String

trait T
  fun f(a: U32): U32
  fun go(): U32 => f(1) + this.f(2)

class C is T
  new create() => None
  fun f(a: U32, b: U32 = 5): U32 => a + b

interface Chain
  fun ref add(): None
  fun total(): U32

class Adds
  var n: U32 = 0
  new create() => None
  fun ref add(x: U32 = 2, y: U32 = 3): None => n = n + x + y
  fun total(): U32 => n

interface Kind
  fun kind(): String

class S[A: Any val]
  new create() => None
  fun kind(x: String = "other"): String => x
  fun kind(x: String = "number"): String iftype A <: U8 => "a " + x

class Nested
  new create() => None
  fun kind(x: String = K(S[U8])): String => "nested " + x

primitive K
  fun apply(k: Kind): String => k.kind()

primitive Calls
  fun part[A: Part ref](a: A): String =>
    try a.f()?.string() else "error" end
  fun chain[A: Chain ref](a: A): U32 =>
    a.>add().>add().total()

actor Main
  new create(env: Env) =>
    let p1: Part = P1
    let p2: Part = P2
    env.out.print(try p1.f()?.string() else "error" end)
    env.out.print(try p2.f()?.string() else "error" end)
    env.out.print(Calls.part[P1](P1) + " " + Calls.part[P2](P2))
    let s: Shown = U8(7)
    env.out.print(s.string())
    env.out.print(C.go().string())
    let c: Chain = Adds
    env.out.print(c.>add().total().string())
    env.out.print(Calls.chain[Adds](Adds).string())
    env.out.print(K(S[U8]) + ", " + K(S[U16]) + ", " + K(Nested))
