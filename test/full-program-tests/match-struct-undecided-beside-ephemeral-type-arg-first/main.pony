// S[X iso, Three] and S[X iso^, Three] have one reach type. Only the second is
// the type that the compiler can't tell from S[X iso^, Two].
class val A
class val Box[T]
class X

type Two is (A | Box[(A | Box[Two])])
type Three is (A | Box[(A | Box[(A | Box[Three])])])

struct S[T, U]
  var n: U8 = 7

primitive P
  fun f(x: ((S[X iso^, Two] ref, U8) | None)): String =>
    match x
    | (let s: S[X iso^, Two] ref, let n: U8) => "S"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(S[X iso^, Three].n.string())
    env.out.print(S[X iso, Three].n.string())
    env.out.print(P.f((S[X iso^, Two], 1)))
