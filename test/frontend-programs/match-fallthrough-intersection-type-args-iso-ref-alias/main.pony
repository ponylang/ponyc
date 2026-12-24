// X and A can both be (C1 & C2), so one object can be a Box[X] and a Box[A].
// The first case's guard can keep the object as a ref and fall through, so
// the second case can't also bind it as iso.
trait C1
trait C2
class Box[X]
  var v: U8 = 0

class Holder[X: C1, A: C2]
  var stash: (Box[X] ref | None) = None

  fun ref keep(y: Box[X] ref): Bool =>
    stash = y
    false

  fun ref f(x: (Box[X] iso | Box[A] iso)) =>
    match consume x
    | let y: Box[X] ref if keep(y) => None
    | let z: Box[A] iso => None
    end

actor Main
  new create(env: Env) =>
    Holder[(C1 & C2), (C1 & C2)].f(recover iso Box[(C1 & C2)] end)
