// lib's T declares foo(): Stringable, and bar() calls string() on foo(). main's
// C overrides foo() to return l.PubH, an alias of lib's private _H. Expects
// "lib._H": in bar(), foo() has T's result type, Stringable.
use l = "lib"
class C is l.T
  new create() => None
  fun foo(): l.PubH => l.MakeH()
actor Main
  new create(env: Env) => env.out.print(C.bar())
