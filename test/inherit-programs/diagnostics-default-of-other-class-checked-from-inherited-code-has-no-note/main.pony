// T's f calls D.g(), whose default argument is a String for a U8, and C
// provides T. The default is D's code, not code C inherits, so the test expects
// its error with no "inherited by C from T" note.
class C is T
  new create() => None
trait T
  fun f(): U8 => D.g()
class D
  new create() => None
  fun g(x: U8 = "not a U8"): U8 => x
actor Main
  new create(env: Env) => env.out.print(C.f().string())
