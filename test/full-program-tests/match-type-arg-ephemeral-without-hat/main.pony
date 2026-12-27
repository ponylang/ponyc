// The programs of CapStarNoteTest.MatchTypeArgEphemeralExhaustive and
// CapStarNoteTest.MatchTypeArgEphemeralWithElse (in test/libponyc/cap_star.cc)
// with the change that their errors suggest: the type argument has no ^.
class C

class Src[A]
  let _make: {(): A^} val
  var _n: USize = 0

  new create(make: {(): A^} val) => _make = make

  fun ref next(): (A^ | None) =>
    _n = _n + 1
    if (_n % 2) == 1 then _make() else None end

primitive P[A]
  fun f(x: Src[A] ref): String =>
    match \exhaustive\ x.next()
    | let n: None => "none"
    | let a: A => "some"
    end

  fun g(make: {(): (A^ | None)} val): String =>
    match make()
    | let a: A => "some"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    let s = Src[C iso]({(): C iso^ => recover iso C end })
    env.out.print(P[C iso].f(s))
    env.out.print(P[C iso].f(s))
    let t = Src[C trn]({(): C trn^ => recover trn C end })
    env.out.print(P[C trn].f(t))
    env.out.print(P[C trn].f(t))
    env.out.print(P[C iso].g({(): (C iso^ | None) => recover iso C end }))
