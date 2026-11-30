// main's val class Bar fills lib's Foo with l.PubH, a public alias of lib's
// private _H, and inherits show(), which calls name() on its argument. Expects
// "lib._H": show() is lib's code, so its call on lib's private type is allowed.
use l = "lib"
class val Bar is l.Foo[l.PubH]
  new val create() => None
actor Main
  new create(env: Env) => env.out.print(Bar.show(l.MakeH()))
