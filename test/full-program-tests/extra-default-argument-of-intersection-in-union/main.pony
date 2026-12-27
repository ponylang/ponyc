// One member of an intersection needs the argument and the other one doesn't,
// so a call can leave it out, in any order of the members.
interface val J1
  fun f(x: U32 = 1): U32

interface val J2
  fun f(x: U32): U32

primitive Z
  fun f(): U32 => 0

primitive Y
  fun f(x: U32 = 5): U32 => x

primitive P
  fun one(u: ((J1 & J2) | Z)): U32 => u.f()
  fun two(u: ((J2 & J1) | Z)): U32 => u.f()
  fun three(u: (Z | (J2 & J1))): U32 => u.f()

actor Main
  new create(env: Env) =>
    env.out.print(
      P.one(Z).string() + P.two(Z).string() + P.three(Y).string()
        + P.one(Y).string())
