// main fills lib's Foo with l.Box[l.PubH], where PubH is a public alias of
// lib's private _H, and Bar inherits f(), which calls name() on a.get().
// Expects "lib._H": f() is lib's code, so the call is allowed.
use l = "lib"
class Bar is l.Foo[l.Box[l.PubH]]
  new create() => None
actor Main
  new create(env: Env) =>
    env.out.print(Bar.f(l.Box[l.PubH](l.MakeH())))
