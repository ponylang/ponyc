"""
The default of a type parameter is a type argument, so it keeps each member
of a union, as the same type argument does when it's written out.
"""

class C

type Either is (C ref | C box)

primitive Kind[A: Any #any]
  fun apply(): String => iftype A <: C box then "box" else "union" end

class G[A: Any #any = (C ref | C box)]
  new create() => None
  fun kind(): String => Kind[A]()

class H[A: Any #any = Either]
  new create() => None
  fun kind(): String => Kind[A]()

primitive M
  fun kind[A: Any #any = (C ref | C box)](): String => Kind[A]()

actor Main
  new create(env: Env) =>
    let g: G = G
    env.out.print("class " + g.kind())
    let h: H[(C ref | C box)] = H
    env.out.print("class with alias " + h.kind())
    env.out.print("method " + M.kind())
    env.out.print("written out " + M.kind[(C ref | C box)]())
    env.out.print("only a box " + M.kind[C box]())
