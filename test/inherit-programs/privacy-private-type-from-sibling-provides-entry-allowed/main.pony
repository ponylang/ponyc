// l2's H provides lib's T[H val] and, beside it, l2's G[_Y], where _Y is
// private to l2. main's C provides H and inherits T's bar(), which calls y() on
// a.get(), and that value is a _Y. Expects "l2._Y secret": in bar(), a.get()
// has the type that A's constraint Getter gives it, the public interface HasY
// val.
use l2 = "l2"
class val C is l2.H
  new val create() => None
actor Main
  new create(env: Env) => env.out.print(C.bar(C))
