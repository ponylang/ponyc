// S provides T as T[U16] but declares m() itself, so C takes T's m() only as
// T[U8]. S's declaration without a body conflicts with it. Expects the error.
trait T[A: Any val]
  fun m(): String => iftype A <: U8 then "u8" else "other" end

trait S is T[U16]
  fun m(): String

class C is (S & T[U8])
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C.m())
