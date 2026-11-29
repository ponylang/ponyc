// S is provided T as T[U8] through S1 and as T[String] through S2, and takes
// T's f() under both. C provides S. Expects one error, for S, and none for C.
trait T[X: Any val]
  fun f(): String => iftype X <: U8 then "u8" else "other" end

trait S1 is T[U8]
trait S2 is T[String]
trait S is (S1 & S2)

class C is S
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C.f())
