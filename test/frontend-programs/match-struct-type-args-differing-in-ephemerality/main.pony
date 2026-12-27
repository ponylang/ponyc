// An S[C iso] is never an S[C iso^], also inside a tuple. So no capture below
// can write through the tag, which another actor can share. An alias can hide
// the ^.
class C

struct S[A: #any*]
  var x: U64 = 7

type Tagged is (S[C iso] tag, U8)
type Eph is C iso^

actor Main
  new create(env: Env) =>
    f((S[C iso], 1))
    g((S[C iso], 1))

  fun f(x: (Tagged | (S[C iso^] ref, U8))) =>
    match x
    | (let s: S[C iso^] ref, let n: U8) => s.x = 9
    end

  fun g(x: (Tagged | (S[Eph] ref, U8))) =>
    match x
    | (let s: S[Eph] ref, let n: U8) => s.x = 9
    end
