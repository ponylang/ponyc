// lib's Foo.g() returns an object literal whose show() calls name() on A inside
// a lambda. main's Bar fills Foo with l.PubH, a public alias of lib's private
// _H. Expects "lib._H": the literal and its lambda are lib's code, so the call
// on lib's private type is allowed.
use l = "lib"
class val Bar is l.Foo[l.PubH]
  new val create() => None
actor Main
  new create(env: Env) => env.out.print(Bar.g(l.MakeH()).show())
