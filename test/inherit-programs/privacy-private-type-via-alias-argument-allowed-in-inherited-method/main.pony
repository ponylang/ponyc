// Bar provides l.Foo[l.PubH], where l.PubH is a public alias of lib's private
// _H, and inherits Foo's f(), which calls x.name(). Main prints through lib's
// Box instead of calling f(). Expects "lib._H": f() is lib's code, so Bar
// compiles.
use l = "lib"
class Bar is l.Foo[l.PubH]
  new create() => None
actor Main
  new create(env: Env) =>
    env.out.print(l.Box[l.PubH](l.MakeH()).show())
