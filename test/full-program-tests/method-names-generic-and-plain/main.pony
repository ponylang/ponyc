trait val T
  fun f[A: Any val](x: U8): String
  fun f_U8_val(x: U8): String

class val C is T
  fun f[A: Any val](x: U8): String => "generic " + x.string()
  fun f_U8_val(x: U8): String => "plain " + x.string()

class val D is T
  fun f[A: Any val](x: U8): String => "D"
  fun f_U8_val(x: U8): String => "D"

actor Main
  new create(env: Env) =>
    show(env, C)
    show(env, D)

  fun show(env: Env, t: T) =>
    env.out.print(t.f[U8](1))
    env.out.print(t.f_U8_val(2))
