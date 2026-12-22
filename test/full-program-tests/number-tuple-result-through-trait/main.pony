interface val HasFrexp
  fun frexp(): Any val

primitive N
  fun frexp(): Any val => None

trait val T
  fun g(): (Any val, I32)

class val C is T
  fun g(): (F64, I32) => (6, 7)

class val D is T
  fun g(): (Any val, I32) => (None, 1)

primitive MakeNumber
  fun apply(): HasFrexp => F64(8)

primitive MakeC
  fun apply(): T => C

actor Main
  // Don't reorder these calls, and don't name `F64` in this constructor. In
  // this order the compiler reaches `(F64, I32)` while it adds `F64`'s methods,
  // which is the case this program tests.
  new create(env: Env) =>
    let h: HasFrexp = N
    h.frexp()
    let d: T = D
    d.g()
    Go(env)

primitive Go
  fun apply(env: Env) =>
    match MakeNumber().frexp()
    | (let a: F64, let b: I32) =>
      env.out.print("frexp " + a.string() + " " + b.string())
    else
      env.out.print("frexp wrong")
    end
    (let x, let y) = MakeC().g()
    match x
    | let i: F64 => env.out.print("g " + i.string() + " " + y.string())
    else
      env.out.print("g wrong")
    end
