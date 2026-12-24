// The compiler can't decide whether S[Two] and S[Three] are the same type.
// Each method tests for one of the two, and the error for the pair is the
// same, so there is one error.
class val A
class val Box[T]

type Two is (A | Box[(A | Box[Two])])
type Three is (A | Box[(A | Box[(A | Box[Three])])])

struct S[T]
  var n: U8 = 7

primitive P
  fun f(x: ((S[Three] ref, U8) | None)): String =>
    match x
    | (let s: S[Three] ref, let n: U8) => "S"
    else
      "else"
    end

  fun g(x: ((S[Two] ref, U8) | None)): String =>
    match x
    | (let s: S[Two] ref, let n: U8) => "S"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f((S[Three], 1)))
    env.out.print(P.g((S[Two], 1)))
