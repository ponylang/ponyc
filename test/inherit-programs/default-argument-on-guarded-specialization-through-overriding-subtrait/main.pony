// S overrides T's unguarded d, and C takes T's guarded d through S as T[U8],
// with that specialization's default argument reified for U8. Expects
// "T u8 u8-default".
trait T[A: Any val]
  fun d(x: String = "plain-default"): String => "T default " + x
  fun d(x: String = iftype A <: U8 then "u8-default" else "other-default" end)
    : String iftype A <: U8 =>
    "T u8 " + x

trait S is T[U8]
  fun d(x: String = "s-default"): String => "S default " + x

class C is S
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C.d())
