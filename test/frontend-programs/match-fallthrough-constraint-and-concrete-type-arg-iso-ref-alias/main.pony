// A can be Wrap[U8], so one object can be a Box[Wrap[U8]] and a Box[A]. The
// first case's guard can keep the object as a ref and fall through, so the
// second case can't also bind it as iso.
class Wrap[X]
class Box[X]
  var v: U8 = 0

class Holder
  var stash: (Box[Wrap[U8]] ref | None) = None

  fun ref keep(y: Box[Wrap[U8]] ref): Bool =>
    stash = y
    false

  fun ref f[X: Any val, A: Wrap[X]](x: (Box[A] iso | Box[Wrap[U8]] iso)) =>
    match consume x
    | let y: Box[Wrap[U8]] ref if keep(y) => None
    | let z: Box[A] iso => None
    end

actor Main
  new create(env: Env) =>
    Holder.f[U8, Wrap[U8]](recover iso Box[Wrap[U8]] end)
