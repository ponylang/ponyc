// R's body holds W[R] iso^, and the program uses the same struct type with the
// alias, with its body and with its body without ^. The pattern must match the
// struct through each of them.
class W[A: #any*]

struct S[A: #any*]
  var x: U64 = 7

type R is (U8 | W[R] iso^)

primitive P
  fun f(x: ((S[(U8 | W[R] iso^)] ref, U8) | (S[U8] ref, U8))): String =>
    match x
    | (let s: S[R] ref, let n: U8) => "alias"
    | (let s: S[U8] ref, let n: U8) => "u8"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f((S[(U8 | W[R] iso^)], 1)))
    env.out.print(P.f((S[U8], 1)))
    env.out.print(Array[S[(U8 | W[R] iso)]].size().string())
