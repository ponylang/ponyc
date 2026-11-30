// p2's T2 fills p1's T1 with p1.PubH1, a public alias of p1's private _H1, and
// main's C provides T2. T1's f() calls name() on its argument. Expects
// "p1._H1": f() is p1's code, so its call on p1's private type is allowed.
use p1 = "p1"
use p2 = "p2"
class C is p2.T2
  new create() => None
actor Main
  new create(env: Env) => env.out.print(C.f(p1.MakeH1()))
