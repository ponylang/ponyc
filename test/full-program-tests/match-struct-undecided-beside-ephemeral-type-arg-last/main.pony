// S[X iso, Three] and S[X iso^, Three] have one reach type. Only the second is
// the type that the compiler can't tell from S[X iso^, Two].
class W[A]

interface GrowTwo[A]
  fun f(): GrowTwo[W[A]]

interface GrowThree[A]
  fun f(): GrowThree[W[A]]

type Two is GrowTwo[U8]
type Three is GrowThree[U8]

class X

struct S[T, U]
  var n: U8 = 7

class HasThree
  let s: S[X iso, Three] = S[X iso, Three]
  let s': S[X iso^, Three] = S[X iso^, Three]

primitive P
  fun f(x: ((S[X iso^, Two] ref, U8) | None)): String =>
    match x
    | (let s: S[X iso^, Two] ref, let n: U8) => "S"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(Array[HasThree].size().string())
    env.out.print(P.f((S[X iso^, Two], 1)))
