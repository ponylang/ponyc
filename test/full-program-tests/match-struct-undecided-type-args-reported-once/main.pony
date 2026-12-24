// The compiler can't decide whether S[Two] and S[Three] are the same type.
// Each method tests for S[Three], and the error for the pair is the same, so
// there is one error.
class W[A]

interface GrowTwo[A]
  fun f(): GrowTwo[W[A]]

interface GrowThree[A]
  fun f(): GrowThree[W[A]]

type Two is GrowTwo[U8]
type Three is GrowThree[U8]

struct S[T]
  var n: U8 = 7

class HasTwo
  let s: S[Two] = S[Two]

primitive P
  fun f(x: ((S[Three] ref, U8) | None)): String =>
    match x
    | (let s: S[Three] ref, let n: U8) => "S"
    else
      "else"
    end

  fun g(x: ((S[Three] ref, U8) | None)): String =>
    match x
    | (let s: S[Three] ref, let n: U8) => "S"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(Array[HasTwo].size().string())
    env.out.print(P.f((S[Three], 1)))
    env.out.print(P.g((S[Three], 1)))
