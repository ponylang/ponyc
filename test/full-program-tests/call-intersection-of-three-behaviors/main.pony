// Only the combination of the three signatures can take both None and a pair
// with a String. No member's method takes every argument that the actor's does.
interface I1
  be m(x: (U8, U8))
  fun box one() => None

interface I2[A: Any val]
  be m(x: (A, U8))
  fun box two() => None

interface I3
  be m(x: ((U8, U8) | None))
  fun box three() => None

actor Printer
  let _out: OutStream
  new create(out: OutStream) => _out = out
  be m(x: (((U8 | String), U8) | None)) =>
    match x
    | (let y: U8, let z: U8) => _out.print("U8 " + y.string())
    | (let y: String, let z: U8) => _out.print(y)
    | None => _out.print("none")
    end
  fun box one() => None
  fun box two() => None
  fun box three() => None

primitive P[A: Any val]
  fun f(x: (I1 tag & I2[A] tag & I3 tag)) =>
    x.m(None)
    x.m((3, 4))

actor Main
  new create(env: Env) =>
    P[(U8 | String)].f(Printer(env.out))
