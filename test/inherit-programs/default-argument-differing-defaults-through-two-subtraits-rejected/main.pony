// C gets f() through S1 and S2, which declare it with defaults 1 and 2. That's
// fine, because C needs its own f() anyway: S1 has a body for it, and S2 has
// none. Expects that error.
trait T
  fun f(x: U8 = 1): U8

trait S1 is T
  fun f(x: U8 = 1): U8 => x

trait S2 is T
  fun f(x: U8 = 2): U8

class C is (S1 & S2)
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C.f().string())
