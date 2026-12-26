// An object literal in a default method of lib's T initializes a field with a C
// function that only lib declares. Expects 5.
use l = "lib"

class C is l.T

actor Main
  new create(env: Env) =>
    env.out.print(C.f().g().string())
