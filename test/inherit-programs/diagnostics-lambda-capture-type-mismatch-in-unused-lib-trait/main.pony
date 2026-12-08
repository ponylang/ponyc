// A lib trait default binds `me = this` and captures it in a lambda as m: U8,
// which the compiler rejects with "right side must be a subtype of left side".
// No type provides the trait. The test expects that one error from the trait's
// text.
use l = "lib"
actor Main
  new create(env: Env) => env.out.print(l.L.x())
