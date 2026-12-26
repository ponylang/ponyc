// C provides Y, which takes m() from l.X, and the body of that m() calls
// u.Thing with lib's alias. main's u names a different package. The test
// expects "ua.Thing 3" from C.m() and ub.Thing from main's own call.
use l = "lib"
use u = "ub"

trait Y is l.X

class C is Y
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print(C.m[U8](3))
    env.out.print(u.Thing.name())
