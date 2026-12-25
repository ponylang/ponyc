"""
`Array[(C ref | C box)]` and `Array[C box]` are two types. A specialization, a
`match` and `is` all tell them apart, and it doesn't matter where ReadC is
declared or how the union is written.
"""

class C

trait T[A: Any #any]
  fun f(): String => "other"
  fun f(): String iftype A <: Array[(C ref | C box)] ref => "both"

class K[A: Any #any] is T[A]

trait Kind[A: Any #read, B: Any #read]
  fun kind(): String => "other"
  fun kind(): String iftype A <: B => "fits"

class Impl[A: Any #read] is Kind[A, ReadC]
  new create() => None

primitive Name[A]

primitive P
  fun which(x: (Array[C box] | Array[ReadC])): String =>
    match x
    | let a: Array[C box] => "box"
    | let a: Array[(C box | C ref)] => "both"
    end

  fun flipped(x: (Array[ReadC] | Array[C box])): String => which(x)

actor Main
  new create(env: Env) =>
    env.out.print(K[Array[ReadC] ref].f() + " " + K[Array[C box] ref].f())
    env.out.print(Impl[C ref].kind() + " " + Impl[C box].kind())
    env.out.print(P.which(Array[ReadC]) + " " + P.which(Array[C box]))

    let c: C box = C
    env.out.print(P.which([c]) + " " + P.flipped([c]))

    let a: Any = Name[(C ref | C box)]
    let b: Any = Name[C box]
    let d: Any = Name[(C box | C ref)]
    env.out.print((a is b).string() + " " + (a is d).string())

type ReadC is (C ref | C box)
