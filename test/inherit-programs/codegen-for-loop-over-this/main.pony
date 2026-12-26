// Each type inherits methods that loop over `this`, and has its own `next` with
// a narrower result than the trait's. Expects "10 10 113 10 6 3 5 14".
trait Counted
  fun ref has_next(): Bool => false
  fun ref next(): (U64 | None) ? => error
  fun ref reset(): None => None

  fun ref total(): U64 =>
    var t: U64 = 0
    for x in this do
      match x | let n: U64 => t = t + n end
    end
    t

  fun ref total_after_reset(): U64 =>
    var t: U64 = 0
    for x in this.>reset() do
      match x | let n: U64 => t = t + n end
    end
    t

  fun ref nested(): U64 =>
    var t: U64 = 0
    for x in (reset(); this) do
      match x | let n: U64 => t = t + (n * 100) end
      for y in this do
        match y | let n: U64 => t = t + n end
      end
    end
    t + 4

  fun ref in_local(): U64 =>
    let i = this.>reset()
    var t: U64 = 0
    while i.has_next() do
      try match i.next()? | let n: U64 => t = t + n end end
    end
    t

  fun ref pairs(other: Counted ref): U64 =>
    var t: U64 = 0
    for (x, y) in (this.>reset(), other.>reset()) do
      match (x, y) | (let a: U64, let b: U64) => t = t + (a * b) end
    end
    t

class Narrow is Counted
  var _i: U64 = 0
  fun ref reset(): None => _i = 0
  fun ref has_next(): Bool => _i < 4
  fun ref next(): U64 => _i = _i + 1; _i

class Generic[A: (Integer[A] val & U64)] is Counted
  var _i: U64 = 0
  fun ref reset(): None => _i = 0
  fun ref has_next(): Bool => _i < 3
  fun ref next(): A ? =>
    _i = _i + 1
    if _i > 9 then error end
    A.from[U64](_i)

trait SubCounted is Counted
  fun ref next(): (U64 | None) => 9

class Sub is SubCounted
  var _i: U64 = 0
  fun ref has_next(): Bool => _i < 2
  fun ref next(): U64 => _i = _i + 1; _i

actor Main is Counted
  var _i: U64 = 0
  fun ref has_next(): Bool => _i < 2
  fun ref next(): U64 => _i = _i + 1; _i + 1

  new create(env: Env) =>
    let n: Narrow ref = Narrow
    let g: Generic[U64] ref = Generic[U64]
    let s: Sub ref = Sub
    env.out.print(" ".join([
      n.total(); n.total_after_reset(); n.nested(); n.in_local()
      g.total(); s.total(); total(); n.pairs(g)
    ].values()))
