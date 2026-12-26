// S1 names f's type parameter B. S2 provides S1, names the type parameter A and
// writes the body, which C1 takes. Merged takes f from both, and C2 writes f
// itself with the name C. f's default Array[...] names the type parameter, so
// for each call it must be the call's type argument, whichever trait the call
// goes through. Expects 170, 170, x0 and 30.
trait S1
  fun f[B: Stringable val](a: B, s: Array[B] = Array[B]): String

trait S2 is S1
  fun f[A: Stringable val](a: A, s: Array[A] = Array[A]): String =>
    a.string() + s.size().string()

trait Merged is (S1 & S2)

class C1 is S2
  new create() => None
class C2 is Merged
  new create() => None
  fun f[C: Stringable val](a: C, s: Array[C] = Array[C]): String =>
    a.string() + s.size().string()

actor Main
  new create(env: Env) =>
    env.out.print(C1.f[U8](17))
    let merged: Merged = C2
    env.out.print(merged.f[U8](17))
    env.out.print(C1~f[String]("x")())
    let s: S1 = C1
    env.out.print(s.f[U8](3))
