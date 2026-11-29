// C1 and C2 get f() from S1, which names its type parameter B, and S2, which
// names it A and writes the body. f's default Array[...] names that type
// parameter, so for each call it must be the call's type argument, whichever
// trait's name the signature took. Expects 170, 170, x0 and 30.
trait S1
  fun f[B: Stringable val](a: B, s: Array[B] = Array[B]): String

trait S2
  fun f[A: Stringable val](a: A, s: Array[A] = Array[A]): String =>
    a.string() + s.size().string()

class C1 is (S1 & S2)
  new create() => None
class C2 is (S2 & S1)
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print(C1.f[U8](17))
    env.out.print(C2.f[U8](17))
    env.out.print(C1~f[String]("x")())
    let s: S1 = C1
    env.out.print(s.f[U8](3))
