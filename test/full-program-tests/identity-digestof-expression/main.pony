class Cell
  let v: U64

  new ref create(v': U64) => v = v'

  fun get(): Cell box => this

  fun part(): Cell box ? => if v == 0 then error else this end

primitive Id
  fun apply[A](a: A): A => consume a

actor Main
  new create(env: Env) =>
    let c = Cell(1)
    let t = (U64(1), U64(2))
    let s = "abc"
    let a: Any val = t
    let u: (U64 | None) = U64(7)

    env.out.print(((digestof c.get()) == (digestof c)).string())
    env.out.print(((digestof (U64(1), U64(2))) == (digestof t)).string())
    env.out.print(((digestof (U64(1), U64(2))) == (digestof a)).string())
    env.out.print(((digestof (c.v + 1)) == (digestof U64(2))).string())
    env.out.print(((digestof (c; s)) == (digestof s)).string())
    env.out.print(((digestof if c.v == 1 then s else "x" end)
      == (digestof s)).string())
    env.out.print(((digestof (try c.part()? else Cell(2) end))
      == (digestof c)).string())
    env.out.print(((digestof None) == (digestof None.create())).string())
    env.out.print(((digestof if c.v == 1 then U64(7) else None end)
      == (digestof u)).string())
    env.out.print(((digestof Id[(U64, U64)](t)) == (digestof t)).string())
    env.out.print(((digestof Id[(U64 | None)](u)) == (digestof U64(7))).string())
