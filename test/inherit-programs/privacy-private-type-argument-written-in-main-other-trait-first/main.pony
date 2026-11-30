// C provides (p2.T2 & p1.T1[p2.PubH]). main writes p2.PubH, a public alias of
// p2's private _H, and T2 fills T1 with the same alias. T1's say() calls name()
// on its argument. Expects "p2 private H", the same as with the provided traits
// in the other order.
use p1 = "p1"
use p2 = "p2"

class C is (p2.T2 & p1.T1[p2.PubH])

actor Main
  new create(env: Env) =>
    env.out.print(C.say(p2.Make.h()))
