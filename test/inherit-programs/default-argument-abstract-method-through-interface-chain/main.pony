// h is abstract in lib's I0, and its default uses lib's private _Priv, so it is
// checked in lib. I1 and I2 take h from I0. E matches them structurally, with
// its own default 9. A call through I1 or I2 that omits the argument runs E's
// default. Expects 9 9.
use l = "lib"

interface I1 is l.I0

interface I2 is I1

class E
  fun h(y: U8 = 9): U8 => y

actor Main
  new create(env: Env) =>
    let i1: I1 = E
    let i2: I2 = E
    env.out.print(i1.h().string())
    env.out.print(i2.h().string())
