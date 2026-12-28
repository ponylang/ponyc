// Do not reorder: keep UT18Run before UT18Z, UT18Q, and UT18G
// so ponyc checks field and method uses before those declarations.
primitive UT18Run
  fun apply(out: _SyncOut) =>
    let z = UT18Z
    z.src.push((3, 4))
    z.result().push((5, 6))
    let a: Array[(U8, U8)] = z.src
    a.push((7, 8))
    try
      out.push("repeated-tuple-in-type-argument-declared-later", z.src(0)?._2.string())
      out.push("repeated-tuple-in-type-argument-declared-later", z.src(1)?._2.string())
      out.push("repeated-tuple-in-type-argument-declared-later", z.src(2)?._2.string())
    end

    let q = UT18Q
    let g: UT18G[U8] = q
    q.take([(1, 9)])
    out.push("repeated-tuple-in-type-argument-declared-later", q.sum.string())
    g.take([(1, 10)])
    out.push("repeated-tuple-in-type-argument-declared-later", q.sum.string())

class UT18Z
  let src: Array[((U8, U8) | (U8, U8))] = []
  new create() => None
  fun ref result(): Array[((U8, U8) | (U8, U8))] => src

class UT18Q is UT18G[U8]
  var sum: U8 = 0
  new create() => None
  fun ref add(n: U8) => sum = sum + n

trait UT18G[A: Any val]
  fun ref add(n: U8)
  fun ref take(x: Array[((U8, A) | (U8, A))]) =>
    try add(x(0)?._2 as U8) end
