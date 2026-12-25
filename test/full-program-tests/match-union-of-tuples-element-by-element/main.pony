// A pattern that is a union of tuples matches a tuple element by element. The
// type of the tuple can be wider than each tuple in the pattern: that of a
// union that is stored in place, or a plain tuple. A match on the captured
// value has to find the tuple that it is.

interface val I
  fun f(): U32

class val One is I
  new val create() => None
  fun f(): U32 => 1

class val Two is I
  new val create() => None
  fun f(): U32 => 2

class val Three is I
  new val create() => None
  fun f(): U32 => 3

type OneOrTwo is ((One, U32) | (Two, U32))
type OneOrNone is ((One, U32) | None)
type InPlace[A: Any val, B: Any val] is (A | B)

primitive Match
  fun show(p: OneOrTwo): String =>
    match p
    | (let c: One, let n: U32) => "One " + n.string()
    | (let c: Two, let n: U32) => "Two " + n.string()
    end

  fun in_place[A: Any val, B: Any val](t: (A | B)): String =>
    match t
    | let p: OneOrTwo => show(p)
    | (let i: I, let n: U32) => "other " + i.f().string() + "," + n.string()
    else
      "else"
    end

  fun exhaustive[A: Any val, B: Any val](t: (A | B | OneOrTwo)): String =>
    match \exhaustive\ t
    | let p: OneOrTwo => show(p)
    | let b: B => "b"
    | let a: A => "a"
    end

  fun cast[A: Any val, B: Any val](t: (A | B)): String =>
    try show(t as OneOrTwo) else "error" end

  fun any(x: Any val): String =>
    let first = match x | let p: OneOrTwo => show(p) else "else" end
    let second = match x | let p: OneOrNone => "OneOrNone" else "else" end
    first + ", " + second

  fun nested(x: Any val): String =>
    match x
    | (let p: OneOrTwo, let n: U8) => show(p) + " in " + n.string()
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    let o = env.out
    o.print(Match.in_place[(One, U32), (I, U32)]((One, 10)))
    o.print(Match.in_place[(One, U32), (I, U32)]((Two, 20)))
    o.print(Match.in_place[(One, U32), (I, U32)]((Three, 30)))
    o.print(Match.exhaustive[(One, U32), (I, U32)]((Two, 40)))
    o.print(Match.exhaustive[(One, U32), (I, U32)]((Three, 50)))
    o.print(Match.cast[(One, U32), (I, U32)]((Two, 60)))
    o.print(Match.cast[(One, U32), (I, U32)]((Three, 70)))

    let t: InPlace[(One, U32), (I, U32)] = (One, 80)
    o.print(Match.any(t))
    let u: (InPlace[(One, U32), (I, U32)] | None) = t
    o.print(Match.any(u))
    let plain: (I, U32) = (Two, 90)
    o.print(Match.any(plain))
    o.print(Match.nested((t, U8(1))))
    o.print(Match.nested((plain, U8(2))))
