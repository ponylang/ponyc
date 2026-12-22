trait val T
  fun val f(x: U8): U64
  fun @val_f(x: U8): U64

class val C is T
  fun val f(x: U8): U64 => 10 + x.u64()
  fun @val_f(x: U8): U64 => 20 + x.u64()

class val D is T
  fun val f(x: U8): U64 => 0
  fun @val_f(x: U8): U64 => 0

actor Main
  new create(env: Env) =>
    show(env, C)
    show(env, D)

  fun show(env: Env, t: T) =>
    env.out.print(t.f(1).string())
    env.out.print(t.val_f(2).string())
