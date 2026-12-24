// The methods put the type arguments in every order, so the check of whether a
// Cx3 is an I5 takes too many steps and stops before it decides. The expression
// pass accepts the case for a test at run time. That test can miss a Cx3,
// although every Cx3 is an I5, so code generation reports an error.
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

actor Main
  new create(env: Env) =>
    let z: Z = Cx3
    env.out.print(f(Cx3))

  fun f(x: (Cx3 ref | None)): String =>
    match x
    | let l: I5 ref => "I5"
    else
      "else"
    end
