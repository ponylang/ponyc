// C provides lib's T[l2.Thing] and also l2's Thing, whose get() returns l2's
// private _Y. T's bar() calls y() on a.get(). Expects "l2._Y secret": in bar(),
// a.get() has the type that A's constraint Getter gives it, the public
// interface HasY val.
use l = "lib"
use l2 = "l2"
class C is (l.T[l2.Thing] & l2.Thing)
  new create() => None
actor Main
  new create(env: Env) => env.out.print(C.bar(l2.Impl))
