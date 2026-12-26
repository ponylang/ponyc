// A lambda in a default method of lib's T calls a C function that only lib
// declares. The method runs on C, which is in this package. Expects 5.
use l = "lib"

class C is l.T

actor Main
  new create(env: Env) =>
    env.out.print(C.f()().string())
