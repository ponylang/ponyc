// S1 declares m itself and S2 provides S1, so S2 has S1's declaration without a
// body, which conflicts with T's m in C. Expects the error.
trait T[A: Any val]
  fun m(): String => iftype A <: U8 then "u8" else "other" end

trait S1 is T[U16]
  fun m(): String

trait S2 is S1

class C is (S2 & T[U8])
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C.m())
