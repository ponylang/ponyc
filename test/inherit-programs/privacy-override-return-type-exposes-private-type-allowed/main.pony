// lib's T declares foo(): _L, a private type of lib, and bar() calls x() on
// foo(). main's C overrides foo() to return l.PubL, a public alias of _L.
// Expects "lib._L": bar() is lib's code, where foo() returns _L, and lib may
// call methods on its own private type.
use l = "lib"
class C is l.T
  new create() => None
  fun foo(): l.PubL => l.MakeL()
actor Main
  new create(env: Env) => env.out.print(C.bar())
