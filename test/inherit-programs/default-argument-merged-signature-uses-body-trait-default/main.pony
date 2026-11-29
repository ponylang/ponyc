// S1 and S2 both declare f with a default whose text is the same, D, but
// names a different primitive in each package. C1 lists S1 first and C2 lists
// S2 first; both take f's body from S2, so both use S2's default. Expects "2"
// twice.
use s1 = "s1"
use s2 = "s2"

class C1 is (s1.S1 & s2.S2)
  new create() => None

class C2 is (s2.S2 & s1.S1)
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print(C1.f().string())
    env.out.print(C2.f().string())
