// C, declared first, provides S, which provides T as both T[U8] and T[String]
// and gets T's f() under both. So S has no body for f, and C doesn't define it.
// Expects one error, for C.
class C is S
  new create() => None

trait T[X: Any val]
  fun f(): String => iftype X <: U8 then "u8" else "other" end

trait S1 is T[U8]
trait S2 is T[String]
trait S is (S1 & S2)

actor Main
  new create(env: Env) => env.out.print(C.f())
