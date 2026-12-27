"""
The type argument is a union whose members are one class. With the constraint
`C #read`, the program can read the class's fields on a value of the type
parameter. Without a constraint, it can call the class's methods in an `iftype`,
also when the members have different capabilities.
"""

class Inner
  var w: U64 = 9

class C
  var v: U64 = 3
  var i: Inner = Inner
  fun me(): this->C => this
  fun inner(): this->Inner => i

type Either is (C box | C box)

class Constrained[A: C #read]
  let a: A
  new create(a': A) => a = a'
  fun f(): U64 => a.v
  fun through(): U64 => a.me().v + a.inner().w

class Narrowed[A]
  let a: A
  new create(a': A) => a = consume a'
  fun f(): U64 => iftype A <: C #read then a.me().v else 0 end
  fun chain(): U64 => iftype A <: C #read then a.me().i.w else 0 end
  fun through(): U64 => iftype A <: C #read then a.inner().w else 0 end

primitive P
  fun f[A: C #read](a: A): U64 => a.v

actor Main
  new create(env: Env) =>
    let c: C ref = C
    env.out.print("constraint " + Constrained[Either](c).f().string())
    env.out.print("viewpoint " + Constrained[Either](c).through().string())
    env.out.print("method " + P.f[Either](c).string())
    let n = Narrowed[(C ref | C box)](c)
    env.out.print("narrowed " + n.f().string())
    env.out.print("chain " + n.chain().string())
    env.out.print("result " + n.through().string())
    let v = Narrowed[(C ref | C val)](c)
    env.out.print("ref or val " + v.f().string())
