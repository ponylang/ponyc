// A call can have the arguments that the longer method takes.
interface I1
  fun f(a: U8, b: U8 = 0): U8

interface I2
  fun f(a: U8): U8

class C
  new create() => None
  fun f(a: U8, b: U8 = 5): U8 => a + b

actor Main
  new create(env: Env) =>
    let x: (I1 & I2) = C
    env.out.print(x.f(1).string())
    let y: (I2 & I1) = C
    env.out.print(y.f(1).string() + y.f(1, 2).string())
