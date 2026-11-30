// T's f takes a default that builds an empty Array of f's own type
// parameter. C is provided f; the default is built with the call's type
// argument, through C, through a partial application and through T. Each line
// is the argument then the array's size: expects "170", "1x0", "190" and
// "150".
trait T
  fun f[A: Stringable val](a: A, s: Array[A] = Array[A]): String =>
    a.string() + s.size().string()

class C is T
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print(C.f[U8](17))
    env.out.print(C.f[String]("1x"))
    let g = C~f[U8](19)
    env.out.print(g())
    let t: T = C
    env.out.print(t.f[U8](15))
