// m is abstract in lib's G0, and its default depends on G0's type argument. G1
// takes m from G0[U16], and G2 takes it from G1. A call through G1 or G2 that
// omits the argument runs F's own default, 9. Expects 9 9.
use l = "lib"

trait G1 is l.G0[U16]

trait G2 is G1

class F is G2
  fun m(x: U16 = 9): U16 => x

actor Main
  new create(env: Env) =>
    let g1: G1 = F
    let g2: G2 = F
    env.out.print(g1.m().string())
    env.out.print(g2.m().string())
