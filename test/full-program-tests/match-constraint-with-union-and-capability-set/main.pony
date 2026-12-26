// A value of type W is a B val or an AB ref. Only an AB is a HasT1, so the match
// never gives a val as a ref.
trait HasT1
  fun ref change(): U8

trait HasT3

class B is HasT3
  new create() => None

class AB is (HasT1 & HasT3)
  var _n: U8 = 0

  new create() => None

  fun ref change(): U8 =>
    _n = _n + 1
    _n

primitive P
  fun one[X: (B val | AB ref), W: (X & HasT3 #any)](w: W): U8 =>
    match w
    | let y: HasT1 ref => y.change()
    else
      100
    end

  fun both[X: (B val | AB ref), W: (X & HasT3 #any)](w: W): U8 =>
    match w
    | let y: (HasT1 ref & HasT3 ref) => y.change()
    else
      100
    end

actor Main
  new create(env: Env) =>
    let ab = AB
    let b: B val = B
    env.out.print(P.one[AB ref, AB ref](ab).string())
    env.out.print(P.both[AB ref, AB ref](ab).string())
    env.out.print(P.one[B val, B val](b).string())
    env.out.print(P.both[B val, B val](b).string())
