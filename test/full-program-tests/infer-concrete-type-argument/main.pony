"""
Calls that infer a type argument for a type parameter that needs a concrete
type, from an argument whose own type isn't concrete. `Sum.of_both` calls a
constructor on the inferred type. `Sum.is_val` returns true only if the
inferred type is the default, `Counter val`.
"""
use @pony_exitcode[None](code: I32)

class Counter
  let _n: U8
  new create(n: U8 = 1) => _n = n
  fun value(): U8 => _n

primitive Sum
  fun of_both[A: Counter #read](a: A): U8 =>
    a.value() + A.create(10).value()

  fun is_val[A: Counter #any = Counter val](a: A): Bool =>
    iftype A <: Counter val then a.value() == 7 else false end

class Holder
  let _c: Counter ref = Counter(5)

  fun get(): (this->Counter ref | Counter val) => _c

  fun sum(): U8 => Sum.of_both(get())

primitive Caller
  fun is_val[T: (Counter iso | Counter trn)](t: T): Bool =>
    Sum.is_val(consume t)

actor Main
  new create(env: Env) =>
    let as_ref: (Counter ref | Counter val) = Counter(2)
    let as_val: (Counter ref | Counter val) = recover val Counter(3) end

    var failed: I32 = 0
    if Sum.of_both(as_ref) != 12 then failed = failed + 1 end
    if Sum.of_both(as_val) != 13 then failed = failed + 2 end
    if Holder.sum() != 15 then failed = failed + 4 end
    if not Caller.is_val[Counter iso](recover iso Counter(7) end) then
      failed = failed + 8
    end
    if not Caller.is_val[Counter trn](recover trn Counter(7) end) then
      failed = failed + 16
    end
    @pony_exitcode(failed)
