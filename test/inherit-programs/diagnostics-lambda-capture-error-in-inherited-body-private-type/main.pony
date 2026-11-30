// A lambda in lib's trait T captures `this` as `me` and calls foo(), whose
// type is lib's private _L. me is a T box, not the T ref^ the capture needs.
// Expects one error, "right side must be a subtype of left side" at the
// lambda in lib, with no note naming C. Using _L in lib's own code is not an
// error.
use l = "lib"
class C is l.T
  new create() => None
actor Main
  new create(env: Env) => env.out.print(C.bar())
