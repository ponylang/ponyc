// main calls name() on a value whose type is l.PubH, a public alias of the
// union of lib's private _H and _H2. Expects "lib._H": an alias that names a
// union makes each member accessible outside lib, so main may call their public
// methods.
use l = "lib"
actor Main
  new create(env: Env) =>
    let x: l.PubH = l.MakeH()
    env.out.print(x.name())
