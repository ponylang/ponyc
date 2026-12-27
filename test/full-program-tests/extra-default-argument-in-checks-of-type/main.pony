// A type counts as the shorter interface in a match that covers it, in an iftype
// and for an `as`. The rest are messages and a constructor of actors, some with
// more parameters than others.
class Loud
  new create() => None
  fun string(excited: Bool = false): String iso^ =>
    (if excited then "loud!" else "loud" end).clone()

class Quiet
  new create() => None
  fun string(): String iso^ => "quiet".clone()

interface val Go
  fun go(): U8

class val G1
  new val create() => None
  fun go(x: U8 = 3): U8 => x

primitive P
  fun all(x: (Loud | Quiet)): String =>
    match \exhaustive\ x
    | let s: Stringable box => s.string()
    end
  fun is_go[A: Any val](a: A): String =>
    iftype A <: Go then a.go().string() else "no" end
  fun as_go(a: Any val): String =>
    try (a as Go).go().string() else "no" end

// Prints the sum of the values from five actors.
actor Sum
  let _out: OutStream
  var _sum: U8 = 0
  var _left: U8 = 5

  new create(out: OutStream) => _out = out

  be add(n: U8) =>
    _sum = _sum + n
    _left = _left - 1
    if _left == 0 then _out.print(_sum.string()) end

actor Act
  let _out: Sum
  new create(out: Sum) => _out = out
  be go(x: U8 = 7) => _out.add(x)

actor Act2
  let _out: Sum
  new create(out: Sum) => _out = out
  be go() => _out.add(20)

actor Made
  let _n: U8

  new create(n: U8 = 4) => _n = n
  be tell(out: Sum) => out.add(_n)

interface tag Goes
  be go()

interface tag Makes
  new tag create()
  be tell(out: Sum)

primitive Q
  fun make[A: Makes tag](out: Sum) => A.create().tell(out)
  fun send(a: (Act | Act2)) => a.go()
  fun via(a: Goes) => a.go()

actor Main
  new create(env: Env) =>
    env.out.print(P.all(Loud) + " " + P.all(Quiet))
    env.out.print(P.is_go[G1](G1) + " " + P.is_go[U8](1))
    env.out.print(P.as_go(G1) + " " + P.as_go(U8(1)))
    let sum = Sum(env.out)
    Q.make[Made](sum)
    Q.send(Act(sum))
    Q.send(Act2(sum))
    Q.via(Act(sum))
    Q.via(Act2(sum))
