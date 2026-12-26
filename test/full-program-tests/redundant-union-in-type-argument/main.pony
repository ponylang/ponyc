"""
`C ref` is a subtype of `C box`, so a value of `(C ref | C box)` is a value of
`C box`. As a type argument the union keeps both members, wherever the type is
declared or written, so that a container has one memory layout.
"""

class C
  let n: U8 = 7

class Box[A: Any #any]
  let v: A
  new create(v': A) => v = consume v'
  fun get(): this->A => v

type M[A] is (A | U8 box)

type One is (None | Array[One])
type Two is (None | Array[(None | Array[Two])])
type Three is (None | Array[(None | Array[(None | Array[Three])])])

actor Main
  new create(env: Env) =>
    let words = Array[(U64 | U64 box)]
    let words': Array[(U64 box | U64)] = words
    words'.push(5)
    try env.out.print("words " + words(0)?.string()) end

    let z = Z
    z.numbers().push(3)
    z.pairs().push((C, 4))
    try env.out.print("numbers " + z.src(2)?.string()) end
    try env.out.print("pairs " + z.src2(0)?._2.string()) end

    let literal: Array[(U8 | U8 box)] = [6; 7]
    try env.out.print("literal " + literal(1)?.string()) end

    env.out.print("box " + Box[(U8 | U8 box)](4).get().string())
    env.out.print("alias " + Box[M[U8]](5).get().string())

    // The compiler can't tell that Two and Three are the same type.
    let one = Array[(One, U8)]
    let either: Array[((Two, U8) | (Three, U8))] = one
    either.push((None, 8))
    try env.out.print("either " + one(0)?._2.string()) end

class Z
  let src: Array[(U8 | U8 box)] = [1; 2]
  let src2: Array[((C ref, U8) | (C box, U8))] =
    Array[((C ref, U8) | (C box, U8))]
  new create() => None
  fun ref numbers(): Array[(U8 box | U8)] => src
  fun ref pairs(): Array[((C ref, U8) | (C box, U8))] => src2
