// The type argument's method has more parameters than the one in the
// constraint. The type argument is an interface, a class and a union.
interface Short
  fun f(): U8

interface Long
  fun f(x: U8 = 1): U8

class C
  new create() => None
  fun f(x: U8 = 2): U8 => x

class D
  new create() => None
  fun f(): U8 => 9

primitive G
  fun g[A: Short ref](a: A): U8 => a.f()

actor Main
  new create(env: Env) =>
    let l: Long = C
    env.out.print(G.g[Long](l).string())
    env.out.print(G.g[C](C).string())
    env.out.print(G.g[D](D).string())
    env.out.print(G.g[Short](C).string())
    env.out.print(G.g[(C | D)](C).string() + G.g[(C | D)](D).string())
