"""
Main reads the types of the fields and methods of the types below it. A type
argument that has a tuple twice has to be the tuple there already, because a
tuple is stored in place and a union as a pointer.
"""

actor Main
  new create(env: Env) =>
    let z = Z
    z.src.push((3, 4))
    z.result().push((5, 6))
    let a: Array[(U8, U8)] = z.src
    a.push((7, 8))
    try
      env.out.print(z.src(0)?._2.string())
      env.out.print(z.src(1)?._2.string())
      env.out.print(z.src(2)?._2.string())
    end

    let q = Q
    let g: G[U8] = q
    q.take([(1, 9)])
    env.out.print(q.sum.string())
    g.take([(1, 10)])
    env.out.print(q.sum.string())

class Z
  let src: Array[((U8, U8) | (U8, U8))] = []
  new create() => None
  fun ref result(): Array[((U8, U8) | (U8, U8))] => src

class Q is G[U8]
  var sum: U8 = 0
  new create() => None
  fun ref add(n: U8) => sum = sum + n

trait G[A: Any val]
  fun ref add(n: U8)
  fun ref take(x: Array[((U8, A) | (U8, A))]) =>
    try add(x(0)?._2 as U8) end
