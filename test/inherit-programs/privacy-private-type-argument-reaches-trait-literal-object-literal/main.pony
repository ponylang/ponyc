// An object literal in main provides lib's Foo with l.PubH, a public alias of
// lib's private _H. Foo.g() returns a literal that calls name() on the captured
// x: A. Expects "lib._H": Foo's literal is lib's code, so its call on lib's
// private type is allowed.
use l = "lib"
actor Main
  new create(env: Env) =>
    let o = object val is l.Foo[l.PubH] end
    env.out.print(o.g(l.MakeH()).show())
