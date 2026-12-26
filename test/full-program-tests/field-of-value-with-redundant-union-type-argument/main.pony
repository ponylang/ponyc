"""
The type argument is a union of one class with several capabilities. A value
of the type parameter is an object of that class, so the program can read the
class's fields on it.
"""

class Inner
  var w: U64 = 9

class C
  var v: U64 = 3
  var i: Inner = Inner
  fun me(): this->C => this
  fun inner(): this->Inner => i

type Either is (C ref | C box)

class Constrained[A: Either]
  let a: A
  new create(a': A) => a = a'
  fun f(): U64 => a.v
  fun through(): U64 => a.me().v + a.inner().w

class Narrowed[A]
  let a: A
  new create(a': A) => a = consume a'
  fun f(): U64 => iftype A <: C #read then a.v else 0 end
  fun chain(): U64 => iftype A <: C #read then a.i.w else 0 end
  fun through(): U64 => iftype A <: C #read then a.inner().w else 0 end

primitive P
  fun f[A: Either](a: A): U64 => a.v

actor Main
  new create(env: Env) =>
    let c: C ref = C
    env.out.print("constraint " + Constrained[Either](c).f().string())
    env.out.print("viewpoint " + Constrained[Either](c).through().string())
    env.out.print("method " + P.f[(C ref | C box)](c).string())
    let n = Narrowed[(C ref | C box)](c)
    env.out.print("narrowed " + n.f().string())
    env.out.print("chain " + n.chain().string())
    env.out.print("result " + n.through().string())
    let v = Narrowed[(C ref | C val)](c)
    env.out.print("ref or val " + v.f().string())
