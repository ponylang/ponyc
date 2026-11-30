// S overrides T's unguarded d and keeps its guarded d. C takes T's guarded d
// through S as T[U8], and D, as T[U32], takes S's d. Expects "T u8" then
// "S default".
trait T[A: Any val]
  fun d(): String => "T default"
  fun d(): String iftype A <: U8 => "T u8"

trait S[B: Any val] is T[B]
  fun d(): String => "S default"

class C is S[U8]
  new create() => None

class D is S[U32]
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print(C.d())
    env.out.print(D.d())
