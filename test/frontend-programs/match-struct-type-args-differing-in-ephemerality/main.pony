// The compiler doesn't tell an S[C iso] from an S[C iso^] in a match yet, also
// inside a tuple
// (ponylang/ponyc#8005). Each capture below could write through a tag that
// another actor shares. An alias can hide the ^.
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
