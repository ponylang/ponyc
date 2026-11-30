// T's f() has a default argument that calls name(), which needs `this`.
// Expects "can't reference 'this' in a default argument" once, at T, with no
// note naming C, which provides T and overrides name().
trait T
  fun name(): String => "T"
  fun f(x: String = name()): String => x
class C is T
  fun name(): String => "C"
actor Main
  fun name(): String => "Main"
  new create(env: Env) => env.out.print(C.f())
