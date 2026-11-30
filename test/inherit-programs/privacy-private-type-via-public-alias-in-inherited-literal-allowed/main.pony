// main's Bar fills lib's Foo with l.PubH, a public alias of lib's private _H.
// Foo.g() returns an object literal whose show() calls name() on the captured
// x: A. Expects "lib._H": the literal is lib's code, so its call on lib's
// private type is allowed.
use l = "lib"
class val Bar is l.Foo[l.PubH]
  new val create() => None
actor Main
  new create(env: Env) => env.out.print(Bar.k().g(l.MakeH()).show())
