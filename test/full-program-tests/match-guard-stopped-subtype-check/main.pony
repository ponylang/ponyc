// The subtype check of Cx3 against I5 stops because it takes too many steps, so
// it proves nothing. The expression pass accepts the case for a test at run
// time, and code generation reports an error, because that test can miss a Cx3.
class Cx[A, B, C]
  fun swap(): Cx[B, A, C] => Cx[B, A, C]
  fun turn(): Cx[B, C, A] => Cx[B, C, A]

interface I[A, B, C, D, E]
  fun swap(): I[B, A, C, D, E]
  fun turn(): I[B, C, D, E, A]

interface Z
  fun swap(): Z
  fun turn(): Z

type Cx3 is Cx[U8, U16, U32]
type I5 is I[U8, U16, U32, U64, String]

primitive P
  fun f(x: (I5 | None)): String =>
    match x
    | let y: Cx3 => "matched"
    else
      "no match"
    end

actor Main
  new create(env: Env) =>
    let z: Z = Cx3
    let i: I5 = z
    env.out.print(P.f(i))
