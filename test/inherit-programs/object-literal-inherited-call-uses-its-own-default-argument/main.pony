// An object literal overrides f with default 2 and inherits g, which calls f().
// The literal's f runs, with its own default. Expects "2".
trait T
  fun f(x: U64 = 1): U64 => x
  fun g(): U64 => f()
actor Main
  new create(env: Env) =>
    let o = object val is T fun f(x: U64 = 2): U64 => x end
    env.out.print(o.g().string())
