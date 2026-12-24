// `U8 ref` and `U8 val` aren't subtypes of each other, so a union of them keeps
// both. A value of the union still has to be stored and passed like a `U8 box`,
// as the number itself.
trait val T
  fun f(x: (U8 ref | U8 val)): U8 box

class val C is T
  fun f(x: U8 box): (U8 ref | U8 val) => x + 1

actor Main
  new create(env: Env) =>
    if local_variable() and float() and bool() and tuple() and method() then
      env.exitcode(1)
    end

  fun local_variable(): Bool =>
    let x: (U8 ref | U8 val) = U8(1)
    let y: U8 box = x
    y == 1

  fun float(): Bool =>
    let x: (F64 ref | F64 val) = F64(1.5)
    let y: F64 box = x
    y == 1.5

  fun bool(): Bool =>
    let x: (Bool ref | Bool val) = true
    let y: Bool box = x
    y == true

  fun tuple(): Bool =>
    let x: ((U8 ref | U8 val), U16) = (U8(2), 3)
    let y: (U8 box, U16) = x
    (y._1 == 2) and (y._2 == 3)

  fun method(): Bool =>
    let t: T = C
    t.f(U8(4)) == 5
