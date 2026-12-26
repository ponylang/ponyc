// S1 and S2 both declare f with a default whose text is the same, D, but
// names a different primitive in each package. S2 provides S1 and gives f a
// body. C1 takes f's body from S2, so it uses S2's default, also in a call
// through S1. Merged takes f from both, and C2 writes f with a default of its
// own. Expects "2" twice, and then "3".
use s1 = "s1"
use s2 = "s2"

class C1 is s2.S2
  new create() => None

trait Merged is (s1.S1 & s2.S2)

class C2 is Merged
  new create() => None
  fun f(x: U8 = 3): U8 => x

actor Main
  new create(env: Env) =>
    let through_s1: s1.S1 = C1
    let merged: Merged = C2
    env.out.print(C1.f().string())
    env.out.print(through_s1.f().string())
    env.out.print(merged.f().string())
