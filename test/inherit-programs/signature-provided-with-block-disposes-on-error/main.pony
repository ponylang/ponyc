// C gets f() from T. f's with block disposes r whether its body returns or
// raises an error. Expects "disposed", "ok", "disposed", "errored".
class Res
  let _env: Env
  new create(env: Env) => _env = env
  fun dispose() => _env.out.print("disposed")

primitive Fail
  fun apply(b: Bool): U8 ? => if b then error else 1 end

trait T
  fun f(env: Env, b: Bool): U8 ? =>
    with r = Res(env) do
      Fail(b)?
    end

class C is T
  new create() => None

actor Main
  new create(env: Env) =>
    try C.f(env, false)?; env.out.print("ok") end
    try C.f(env, true)? else env.out.print("errored") end
