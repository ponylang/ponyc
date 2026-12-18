// In T[U8], the guard of T's specialization is true, so the specialization is
// the unguarded d of T[U8]. S's own unguarded d overrides it, and C takes S's.
// Expects "s-plain".
trait T[A: Any val]
  fun d(): String => "plain"
  fun d(): String iftype A <: U8 val => "u8"

trait S is T[U8]
  fun d(): String => "s-plain"

class C is S
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C.d())
