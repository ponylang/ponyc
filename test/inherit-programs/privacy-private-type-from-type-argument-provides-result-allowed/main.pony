// main fills lib's T with l2.Thing, whose get() comes from l2's G[_Y] and
// returns l2's private _Y. T's bar() calls y() on a.get(). Expects "l2._Y
// secret": in bar(), a.get() has the type that A's constraint Getter gives it,
// the public interface HasY val.
use l = "lib"
use l2 = "l2"
class C is l.T[l2.Thing]
  new create() => None
actor Main
  new create(env: Env) => env.out.print(C.bar(l2.Thing))
