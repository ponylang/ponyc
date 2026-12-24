// The methods put the type arguments in every order, so the check of whether a
// Cx3 is an I5 takes too many steps and stops before it decides. The type
// argument puts the two in one operand, where the first case's result rests on
// that check, and so does the second's.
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
  fun f[A](x: (A | I5 ref)): String =>
    match x
    | let l: I5 ref => "I5"
    | let a: A! => "A"
    end

actor Main
  new create(env: Env) =>
    let z: Z = Cx3
    env.out.print(P.f[Cx3 val](recover val Cx3 end))
