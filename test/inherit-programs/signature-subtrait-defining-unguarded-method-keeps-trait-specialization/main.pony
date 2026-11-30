// S defines its own unguarded d, and C takes T's guarded d through S as
// T[U8]. Expects "u8".
trait T[A: Any val]
  fun d(): String => "plain"
  fun d(): String iftype A <: U8 val => "u8"

trait S is T[U8]
  fun d(): String => "s-plain"

class C is S
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C.d())
