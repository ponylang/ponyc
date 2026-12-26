// Default methods of lib's trait T and interface I call a C function that only
// lib declares. C, in this package, gets both. Expects 5 from f and 6 from h,
// each on C and through the type that declares it.
use l = "lib"

class C is (l.T & l.I)

actor Main
  new create(env: Env) =>
    let t: l.T = C
    let i: l.I = C
    env.out.print(C.f().string())
    env.out.print(t.f().string())
    env.out.print(C.h().string())
    env.out.print(i.h().string())
