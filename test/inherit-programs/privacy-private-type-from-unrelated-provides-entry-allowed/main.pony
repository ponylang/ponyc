// C provides lib's T[C] and, beside it, l2's H, which fills l2's G with l2's
// private _Y. T's bar() calls y() on a.get(), and C is its own A, so that value
// is a _Y. Expects "l2._Y secret": in bar(), a.get() has the type that A's
// constraint Getter gives it, the public interface HasY val.
use l = "lib"
use l2 = "l2"
class val C is (l.T[C] & l2.H)
  new val create() => None
actor Main
  new create(env: Env) => env.out.print(C.bar(C))
