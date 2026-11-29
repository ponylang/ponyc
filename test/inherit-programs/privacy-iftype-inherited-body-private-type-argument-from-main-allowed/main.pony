// main fills lib's Foo with l.PubH, a public alias of lib's private _H, and
// f() narrows A with iftype before calling name(). Expects "lib._H": f() is
// lib's code, so its call on lib's private type is allowed.
use l = "lib"
class Bar is l.Foo[l.PubH]
  new create() => None
actor Main
  new create(env: Env) => env.out.print(Bar.f(l.MakeH()))
