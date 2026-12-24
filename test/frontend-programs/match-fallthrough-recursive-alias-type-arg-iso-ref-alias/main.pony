// With A as the recursive alias R, Cell[R] provides Getter[R]: its get()
// returns R, which is (U8 | Wrap[R]), the result of Getter[R]'s get(). So one
// object can be a Getter[A] and a Cell[A]. The first case's guard can keep
// the object as a ref and fall through, so the second case can't also bind
// it as iso.
class Wrap[X]
type R is (U8 | Wrap[R])

class Cell[A]
  var v: U8 = 0
  fun get(): A ? => error

interface Getter[B]
  fun get(): (U8 | Wrap[B]) ?

class Holder
  var stash: (Cell[R] ref | None) = None

  fun ref keep(y: Any ref): Bool =>
    match y
    | let c: Cell[R] ref => stash = c
    end
    false

  fun ref f[A](x: (Cell[A] iso | Getter[A] iso)) =>
    match consume x
    | let y: Getter[A] ref if keep(y) => None
    | let z: Cell[A] iso => None
    end

actor Main
  new create(env: Env) =>
    Holder.f[R](recover iso Cell[R] end)
