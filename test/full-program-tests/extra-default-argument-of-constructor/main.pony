// The constraint's constructor has no parameters.
interface Make
  new create()

class C
  let n: U8
  new create(n': U8 = 4) => n = n'
  fun get(): U8 => n

interface Get
  new create()
  fun get(): U8

primitive G
  fun g[A: Get ref](): U8 => A.create().get()

actor Main
  new create(env: Env) =>
    env.out.print(G.g[C]().string())
