// T's f() returns the literal 300 as A. In T, A can be U64, so 300 is valid
// there, and C, which provides T[U8], runs the same code: the value wraps to
// 44, as it does for a generic function called with U8. Expects "44 300 44".
trait T[A: (Real[A] val & Number)]
  fun f(): A => 300

class C is T[U8]
  new create() => None

class D is T[U64]
  new create() => None

primitive G
  fun g[A: (Real[A] val & Number)](): A => 300

actor Main
  new create(env: Env) =>
    env.out.print(C.f().string() + " " + D.f().string() + " " +
      G.g[U8]().string())
