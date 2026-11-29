// lib's Foo.g() returns a Foo[A] object literal with no captures whose look()
// calls name() on A. main's Bar fills Foo with l.PubH, a public alias of lib's
// private _H. Expects "lib._H": the literal is lib's code, so its call on lib's
// private type is allowed.
use l = "lib"
class val Bar is l.Foo[l.PubH]
  new val create() => None
actor Main
  new create(env: Env) => env.out.print(Bar.g().look(l.MakeH()))
