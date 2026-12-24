// The case is in a package that this program only uses. The type arguments in
// the provides lists of Mine and of the second object literal make it unsafe.
use "lib"

type Item is G[X] val

class Mine[B] is Finder[Item]

actor Main
  new create(env: Env) =>
    let safe = object is Finder[String] end
    let unsafe = object is Finder[G[Y] val] end
    env.out.print(safe.z("s"))
    env.out.print(unsafe.z(recover val G[Y](Y) end))
    env.out.print(Mine[U8].z(recover val G[X](X) end))
