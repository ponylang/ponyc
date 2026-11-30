// main calls name() on a value whose type is l.PubH, a public alias of lib's
// private _H. Expects "lib._H": the alias makes _H accessible outside lib, so
// main may call its public methods. lib's trait Foo, which nothing provides,
// adds no errors.
use l = "lib"
actor Main
  new create(env: Env) =>
    let x: l.PubH = l.MakeH()
    env.out.print(x.name())
