// One member of the intersection doesn't have the parameter.
interface I1
  fun f(x: U8): String

interface I2
  fun f(): String

class D
  new create() => None
  fun f(x: U8 = 1): String => x.string()

class C
  new create() => None
  fun f(): String => "c"

actor Main
  new create(env: Env) =>
    let u: ((I1 & I2) | C) = D
    env.out.print(u.f())
    let v: (C | (I2 & I1)) = C
    env.out.print(v.f())
