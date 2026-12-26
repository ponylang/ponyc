"""
The constraint takes a C val and a C box. A value of the type parameter is
always a C box, so the program can call the methods of C on it.
"""

class C
  fun num(): USize => 7
  fun me(): this->C => this

type Either is (C val | C box)

primitive P
  fun direct[A: Either](a: A): USize => a.num()
  fun through[A: Either, B: A](b: B): USize => b.num()
  fun view[A: Either](a: A): USize => a.me().num()
  fun narrowed[A: Any #any](a: A): USize =>
    iftype A <: Either then a.me().num() else 0 end

actor Main
  new create(env: Env) =>
    let v: C val = recover C end
    let r: C ref = C
    env.out.print("direct " + (P.direct[C val](v) + P.direct[C box](r)).string())
    env.out.print("through " + P.through[C val, C val](v).string())
    env.out.print("view " + (P.view[C val](v) + P.view[C box](r)).string())
    env.out.print("narrowed val " + P.narrowed[C val](v).string())
    env.out.print("narrowed box " + P.narrowed[C box](r).string())
    env.out.print("narrowed ref " + P.narrowed[C ref](r).string())
