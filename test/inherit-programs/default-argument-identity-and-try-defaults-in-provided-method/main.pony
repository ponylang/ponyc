// C gets f() from T. f's defaults are an identity test on a primitive and a
// try whose body always errors. Each is checked once, in T, and C's calls use
// them as T checked them. Expects "true".
primitive P

trait T
  fun f(x: Bool = (P is P), y: Bool = try error else true end): Bool =>
    x and y

class C is T
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C.f().string())
