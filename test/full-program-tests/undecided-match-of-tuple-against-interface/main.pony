// Whether Cx[U8, U16, U32] is a subtype of I[U8, U16, U32, U64, String] takes
// too many steps to decide, because the methods put the type arguments in every
// order. The program gets past the check of all its types, because Cx is a
// subtype of Z, and Z is one of the I. The tuple with a Cx isn't boxed, so the
// match has no type descriptor to test at run time.
class Cx[A, B, C]
  fun swap(): Cx[B, A, C] => Cx[B, A, C]
  fun turn(): Cx[B, C, A] => Cx[B, C, A]

interface I[A, B, C, D, E]
  fun swap(): I[B, A, C, D, E]
  fun turn(): I[B, C, D, E, A]

interface Z
  fun swap(): Z
  fun turn(): Z

primitive P
  fun apply[A, B](x: B): String =>
    match consume x
    | let t: A => "match"
    else
      "no match"
    end

actor Main
  new create(env: Env) =>
    let c: Cx[U8, U16, U32] = Cx[U8, U16, U32]
    let z: Z = c
    env.out.print(
      P[(I[U8, U16, U32, U64, String], U8), (Cx[U8, U16, U32], U8)]((c, 1)))
