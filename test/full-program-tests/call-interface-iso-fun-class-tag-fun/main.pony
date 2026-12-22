interface I
  fun iso i(): (U8 | None)
  fun trn t(): (U8 | None)

class C
  new create() => None
  fun tag i(): U8 => 7
  fun tag t(): U8 => 8

actor Main
  new create(env: Env) =>
    let x: I iso = recover iso C end
    env.out.print((consume x).i().string())
    let y: I trn = recover trn C end
    env.out.print((consume y).t().string())
