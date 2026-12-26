// The compiler can't tell S[X iso^, Two] from S[X iso^, Three]. S[X iso, Two]
// is another type than both, so the match on it compiles.
class W[A]

interface GrowTwo[A]
  fun f(): GrowTwo[W[A]]

interface GrowThree[A]
  fun f(): GrowThree[W[A]]

type Two is GrowTwo[U8]
type Three is GrowThree[U8]

class X

struct S[T: #any*, U]
  var n: U8 = 7

class HasThree
  let s: S[X iso^, Three] = S[X iso^, Three]

primitive P
  fun f(x: ((S[X iso, Two] ref, U8) | None)): String =>
    match x
    | (let s: S[X iso, Two] ref, let n: U8) => "S"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(S[X iso^, Two].n.string())
    env.out.print(Array[HasThree].size().string())
    env.out.print(P.f((S[X iso, Two], 1)))
