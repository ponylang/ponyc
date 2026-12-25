"""
The type of a value is the same in a tuple as outside of it, however the
program writes it, so all of these arrays have the same type.
"""

class C

type OrBox[A] is (A | C box)

class Box[A]
  let _a: A
  new create(a: A) => _a = consume a
  fun ref pair(): (A!, U8) => (_a, 1)
  fun ref through_alias(): (OrBox[A!], U8) => (_a, 2)
  fun ref written_out(): ((A! | C box), U8) => (_a, 3)

actor Main
  new create(env: Env) =>
    let b = Box[(C ref | C box)](C)
    let local: ((C ref | C box), U8) = b.pair()
    (let c, let n) = b.pair()
    var all = [b.pair()]
    all = [local]
    all = [(c, n)]
    let from_parts = [(c, n)]
    all = from_parts
    all = [b.through_alias()]
    let aliased = [b.through_alias()]
    all = aliased
    let written = [b.written_out()]
    all = written
    for (_, i) in all.values() do env.out.print(i.string()) end
