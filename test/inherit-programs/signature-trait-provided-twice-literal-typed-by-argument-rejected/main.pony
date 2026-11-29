// C provides T as both T[U8] and T[U16] and takes T's m(), whose literal 1 is
// a U8 under one and a U16 under the other. Expects the error for m().
trait T[A: (Integer[A] val & Unsigned)]
  fun describe(x: A): String
  fun m(): String => describe(1)

class C is (T[U8] & T[U16])
  new create() => None
  fun describe(x: (U8 | U16)): String =>
    match x
    | let _: U8 => "u8"
    | let _: U16 => "u16"
    end

actor Main
  new create(env: Env) => env.out.print(C.m())
