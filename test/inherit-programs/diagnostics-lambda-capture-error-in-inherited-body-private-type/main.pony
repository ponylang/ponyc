// A lambda in lib's trait T binds `me = this` and captures me twice: as m: U8,
// which a T is not, and by name, to call foo(), whose type is lib's private
// _L. Expects one error, "right side must be a subtype of left side" at the
// lambda in lib, with no note naming C. Using _L in lib's own code is not an
// error.
use l = "lib"
class C is l.T
  new create() => None
actor Main
  new create(env: Env) => env.out.print(C.bar())
