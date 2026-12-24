// Two and Three are one type, and so are S[Two] and S[Three]. The type checker
// can't compare them, because it stops after a number of nested levels. So the
// compiler can't decide whether the test for an S[Three] has to accept the type
// descriptor of an S[Two], and this is an error.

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

actor Main
  new create(env: Env) =>
    env.out.print(P.f((S[Three], 1)))
    env.out.print(S[Two].n.string())
