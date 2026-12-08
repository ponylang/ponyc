// A lib trait default binds `me = this` and captures it in a lambda as m: U8,
// which the compiler rejects with "argument not assignable to parameter". No
// type provides the trait. The test expects that one error from the trait's
// text.
use l = "lib"
actor Main
  new create(env: Env) => env.out.print(l.L.x())
