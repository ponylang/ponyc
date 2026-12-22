// S is provided T as T[U8] through S1 and as T[String] through S2, and gets
// T's f() under both. C provides S and doesn't define f. Expects one error,
// for C, and none for S.
trait T[X: Any val]
  fun f(): String => iftype X <: U8 then "u8" else "other" end

trait S1 is T[U8]
trait S2 is T[String]
trait S is (S1 & S2)

class C is S
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C.f())
