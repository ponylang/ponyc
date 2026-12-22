interface I1[A: Any val]
  fun tag m(x: A): None
  fun box one() => None

interface I2
  be m(x: U8)
  fun box two() => None

actor Printer
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out

  be m(x: (U8 | String)) =>
    match x
    | let y: U8 => _out.print("U8 " + y.string())
    | let y: String => _out.print(y)
    end

  fun box one() => None
  fun box two() => None

primitive P[A: Any val]
  fun first(x: (I2 tag & I1[A] tag)) => x.m(3)
  fun last(x: (I1[A] tag & I2 tag), y: A) => x.m(y)

actor Main
  new create(env: Env) =>
    let a = Printer(env.out)
    P[(U8 | String)].first(a)
    P[(U8 | String)].last(a, "four")
