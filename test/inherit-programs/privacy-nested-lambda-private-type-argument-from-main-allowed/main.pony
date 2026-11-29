// main fills lib's Foo with l.PubH, a public alias of lib's private _H, and
// f() calls name() inside a lambda nested in another lambda. Expects "lib._H":
// both lambdas are lib's code, so the call on lib's private type is allowed.
use l = "lib"
class Bar is l.Foo[l.PubH]
  new create() => None
actor Main
  new create(env: Env) => env.out.print(Bar.f(l.MakeH()))
