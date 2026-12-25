"""
An alias of a union keeps all members for a constraint or a type argument. A
value of the alias still has the members that a value of `C box` has.
"""
use "collections"

class C
  let n: U8 = 4
  fun box same(): this->C => this
  fun it(): It[this->C] => It[this->C](this)

class It[X: Any #read]
  let a: X
  new create(a': X) => a = a'
  fun get(): this->X => a

type U is (C ref | C box)
type A is (Array[U8] ref | Array[U8] val | Array[U8] box)
type AA is A
type M is (Map[String, U8] val | Map[String, U8] box)
type L is ({(U8): U8} val | {(U8): U8} box)
type T is ((C ref, U8) | (C box, U8))

primitive P
  fun sum(a: AA): U8 =>
    var t: U8 = 0
    for v in a.values() do t = t + v end
    t + a.size().u8()
  fun map(m: M): U8 =>
    var t: U8 = 0
    for (k, v) in m.pairs() do t = t + v end
    t + try m("a")? else 0 end
  fun call(l: L): U8 => l(2)
  fun same(u: U): C box => u.same()
  fun through(u: U): C box => u.it().get()
  fun pair(t: T): T => t
  fun second(t: T): U8 => t._2
  fun split(t: T): U8 => (let a, let b) = t; a.n + b

actor Main
  new create(env: Env) =>
    env.out.print("sum " + P.sum([1; 2; 3]).string())
    let m: Map[String, U8] = Map[String, U8]
    m("a") = 3
    env.out.print("map " + P.map(m).string())
    env.out.print("call " + P.call({(x) => x + 1}).string())
    env.out.print("same " + P.same(C).n.string())
    env.out.print("through " + P.through(C).n.string())
    let t: T = (C, 3)
    env.out.print("second " + P.second(P.pair(t)).string())
    env.out.print("split " + P.split(t).string())
    let l: L = {(x) => x + 2}
    env.out.print("literal " + l(1).string())
