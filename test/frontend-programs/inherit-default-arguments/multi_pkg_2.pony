use s1 = "s1"
use s2 = "s2"

class D74C1 is s2.D74S2
  new create() => None

trait D74Merged is (s1.D74S1 & s2.D74S2)

class D74C2 is D74Merged
  new create() => None
  fun f(x: U8 = 3): U8 => x

primitive D74Run
  fun apply(env: Env) =>
    let through_s1: s1.D74S1 = D74C1
    let merged: D74Merged = D74C2
    _P(env,
      "default-argument-same-text-names-other-primitive-in-each-package",
      D74C1.f().string())
    _P(env,
      "default-argument-same-text-names-other-primitive-in-each-package",
      through_s1.f().string())
    _P(env,
      "default-argument-same-text-names-other-primitive-in-each-package",
      merged.f().string())
