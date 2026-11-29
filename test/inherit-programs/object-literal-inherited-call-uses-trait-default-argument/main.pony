// An object literal overrides f with default 2 and inherits g, which calls f().
// g is written in T, so the call takes T's default 1 and runs the literal's f.
// Expects "1".
trait T
  fun f(x: U64 = 1): U64 => x
  fun g(): U64 => f()
actor Main
  new create(env: Env) =>
    let o = object val is T fun f(x: U64 = 2): U64 => x end
    env.out.print(o.g().string())
