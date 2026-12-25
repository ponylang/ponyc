"""
A member of an intersection is a value, so a union that is one type as a value
can be a member: written out, through an alias, and as a type argument.
"""

trait val Version
  fun name(): String

primitive HTTP10 is Version
  fun name(): String => "1.0"

type VersionBox is ((HTTP10 | Any box) & Version box)

trait T1
  fun a(): U64 => 1

trait T2
  fun b(): U64 => 2

class C is (T1 & T2)

type OneOf is (T1 val | T1 box)
type Both is (OneOf & T2 box)
type With[A] is (A & T2 box)

primitive Sum
  fun apply(x: (OneOf & T2 box)): U64 => x.a() + x.b()

actor Main
  new create(env: Env) =>
    let v: VersionBox = HTTP10
    env.out.print("version " + v.name())
    let q: Both = C
    env.out.print("alias " + Sum(q).string())
    let w: With[(T1 val | T1 box)] = C
    env.out.print("generic alias " + (w.a() + w.b()).string())
    let es = Array[((T1 val | T1 box) & T2 box)]
    es.push(C)
    let gs = Array[With[OneOf]]
    gs.push(C)
    for e in es.values() do env.out.print("element " + Sum(e).string()) end
    for g in gs.values() do env.out.print("alias element " + Sum(g).string()) end
