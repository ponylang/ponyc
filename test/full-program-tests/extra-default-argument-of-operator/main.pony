// The method of an operator can have more parameters.
class V
  let n: U32
  new create(n': U32) => n = n'
  fun add(o: V box, x: U32 = 1): U32 => n + o.n + x

interface Add
  fun add(o: V box): U32

primitive G
  fun apply[T: Add #read](t: T, o: V): U32 => t + o

actor Main
  new create(env: Env) =>
    env.out.print(G[V](V(2), V(3)).string())
    let a: Add = V(4)
    env.out.print((a + V(5)).string())
