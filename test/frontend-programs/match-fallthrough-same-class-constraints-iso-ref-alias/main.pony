// A and B can both be Wrap[U8], so one object can be a Box[B] and a Box[A].
// The first case's guard can keep the object as a ref and fall through, so
// the second case can't also bind it as iso.
class Wrap[X]
class Box[X]
  var v: U8 = 0

class Holder
  var stash: (Box[Wrap[U8]] ref | None) = None

  fun ref keep(y: Any ref): Bool =>
    match y
    | let b: Box[Wrap[U8]] ref => stash = b
    end
    false

  fun ref f[X: Any val, Y: Any val, A: Wrap[X], B: Wrap[Y]](
    x: (Box[A] iso | Box[B] iso))
  =>
    match consume x
    | let y: Box[B] ref if keep(y) => None
    | let z: Box[A] iso => None
    end

actor Main
  new create(env: Env) =>
    Holder.f[U8, U8, Wrap[U8], Wrap[U8]](recover iso Box[Wrap[U8]] end)
