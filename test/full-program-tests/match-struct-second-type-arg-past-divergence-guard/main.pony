// The compiler can't decide whether Two and Three are the same type, but U8
// and U16 differ, so S[Three, U8] and S[Two, U16] are different types.
class W[A]

interface GrowTwo[A]
  fun f(): GrowTwo[W[A]]

interface GrowThree[A]
  fun f(): GrowThree[W[A]]

type Two is GrowTwo[U8]
type Three is GrowThree[U8]

struct S[T, U]
  var n: U8 = 7

primitive P
  fun f(x: ((S[Three, U8] ref, U8) | None)): String =>
    match x
    | (let s: S[Three, U8] ref, let n: U8) => "S"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f((S[Three, U8], 1)))
    env.out.print(S[Two, U16].n.string())
