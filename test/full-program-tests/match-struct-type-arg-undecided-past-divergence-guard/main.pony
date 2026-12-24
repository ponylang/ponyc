// Whether Two and Three are one type has no answer, because their type
// arguments grow each time that their methods are compared. So the compiler
// can't decide whether the test for an S[Three] has to accept the type
// descriptor of an S[Two], and this is an error. HasTwo is only a type
// argument. With an S[Two] that the program uses, the error comes before code
// generation.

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

actor Main
  new create(env: Env) =>
    env.out.print(P.f((S[Three], 1)))
    env.out.print(Array[HasTwo].size().string())
