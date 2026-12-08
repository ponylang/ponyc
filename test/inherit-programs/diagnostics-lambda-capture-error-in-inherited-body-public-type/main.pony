// A lambda in lib's trait T binds `me = this` and captures me twice: as m: U8,
// which a T is not, and by name. C in main provides T. Expects "argument not
// assignable to parameter" once, at the lambda in lib, with no note naming C.
use l = "lib"
class C is l.T
  new create() => None
actor Main
  new create(env: Env) => env.out.print(C.bar())
