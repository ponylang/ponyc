// main fills lib's Mid with l.PubH, a public alias of lib's private _H, and Mid
// fills Foo with Box[X]. Bar inherits Foo's f(), which calls name() on a.get().
// Expects "lib._H": f() is lib's code, so the call is allowed.
use l = "lib"
class Bar is l.Mid[l.PubH]
  new create() => None
actor Main
  new create(env: Env) =>
    env.out.print(Bar.f(l.Box[l.PubH](l.MakeH())))
