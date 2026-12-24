// Whether Cx[U8, U16, U32] is a subtype of I[U8, U16, U32, U64, String] takes
// too many steps to decide, because the methods put the type arguments in every
// order. An I can hold a Cx, so the match can't be left out as one that never
// succeeds.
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
    | let c: A => "match"
    else
      "no match"
    end

actor Main
  new create(env: Env) =>
    let z: Z = Cx[U8, U16, U32]
    let i: I[U8, U16, U32, U64, String] = z
    env.out.print(
      P[Cx[U8, U16, U32], I[U8, U16, U32, U64, String]](i))
