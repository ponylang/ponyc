// The default argument of a method of lib's T calls a C function that only lib
// declares. C, in this package, gets the method. Expects 5 on C and through T,
// and then the 7 that the last call passes.
use l = "lib"

class C is l.T

actor Main
  new create(env: Env) =>
    let t: l.T = C
    env.out.print(C.f().string())
    env.out.print(t.f().string())
    env.out.print(t.f(7).string())
