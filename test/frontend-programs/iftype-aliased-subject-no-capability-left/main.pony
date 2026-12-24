use @pony_exitcode[None](code: I32)

// An alias of a `C trn` is a `C box`. So a `C trn` meets a condition on `A!`
// that needs a `C box` in `#read`, although a trn isn't in `#read`.

trait T

class C is T
  let n: U8 = 7

  fun box me(): this->C => this

primitive P
  fun branch[A: C trn](a: A): U8 =>
    iftype A! <: (C box & T #read) then
      let b: C box = a.me()
      b.n
    else
      0
    end

  fun guarded[A: C trn, Z: T #read](a: A): U8 => 0
  fun guarded[A: C trn, Z: T #read](a: A): U8 iftype A! <: (C box & Z) =>
    let b: C box = a.me()
    b.n

  fun chained[A: C trn, B: A, Z: T #read](b: B): U8 => 0
  fun chained[A: C trn, B: A, Z: T #read](b: B): U8 iftype A! <: (C box & Z) =>
    let c: C box = b.me()
    c.n

actor Main
  new create(env: Env) =>
    let ok =
      (P.branch[C trn](recover trn C end) == 7) and
      (P.guarded[C trn, C box](recover trn C end) == 7) and
      (P.guarded[C trn, C val](recover trn C end) == 0) and
      (P.chained[C trn, C trn, C box](recover trn C end) == 7)
    @pony_exitcode(if ok then 1 else 0 end)
