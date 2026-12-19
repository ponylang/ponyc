// In T[U8], the guard of T's specialization is true, so the specialization is
// the unguarded d of T[U8]. S's own unguarded d overrides it, with its own
// default argument, and C takes S's. Expects "S default s-default".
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
