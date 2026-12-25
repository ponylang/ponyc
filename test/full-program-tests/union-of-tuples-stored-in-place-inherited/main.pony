// Z gets the body of mk from T with U8 for A, and both unions are the tuple
// (U8, U8) then.

class Z is T[U8]

actor Main
  new create(env: Env) =>
    let a: Array[(U8, U8)] = Z.mk((5, 6))
    let t: T[U8] = Z
    let b: Array[(U8, U8)] = t.mk((5, 7))
    try env.out.print(a(0)?._2.string() + " " + b(0)?._2.string()) end

trait T[A: Any val]
  fun mk(q: (U8, U8)): Array[((A, U8) | (U8, U8))] =>
    let x = Array[((A, U8) | (U8, U8))]
    x.push(q)
    x
