// T.g calls f() with no argument. T's f has default 1 and C overrides f with
// default 2. C.g() uses T's default, since g is written in T; expects 1.
trait T
  fun f(x: U64 = 1): U64 => x
  fun g(): U64 => f()
class val C is T
  new val create() => None
  fun f(x: U64 = 2): U64 => x
actor Main
  new create(env: Env) =>
    env.out.print(C.g().string())
