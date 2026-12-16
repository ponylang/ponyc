primitive _Helper
  fun f(a: U32, b: U32): U32 => a + b

actor Main
  new create(env: Env) =>
    let _ = env
    _Helper.f(where b = 2, a = 1)
