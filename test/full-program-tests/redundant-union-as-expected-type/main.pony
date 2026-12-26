"""
The parameter's type is a union that is one type as a value. The compiler takes
the types of a lambda, an array literal, and a tuple's elements from it.
"""

class C
  let n: U8 = 4

class Box[A]
  let v: A
  new create(v': A) => v = consume v'
  fun get(): this->A => v

type F is ({(U8): U8} val | {(U8): U8} box)
type Two[X] is ((X, U8) | (C box, U8))

primitive Size
  fun apply(xs: Array[(C ref | C box)]): USize => xs.size()

actor Main
  new create(env: Env) =>
    let f = Box[F]({(x) => x + 1})
    env.out.print("lambda " + f.get()(4).string())

    let a = Box[(Array[U8] val | Array[U8] box)]([1; 2])
    env.out.print("array " + a.get().size().string())

    let t = Box[Two[C ref]]((C, 5))
    env.out.print("element " + t.get()._2.string())
    (let c, let m) = t.get()
    env.out.print("elements " + (c.n + m).string())

    let b: C box = C
    env.out.print("as " + Size([as (C ref | C box): b]).string())
