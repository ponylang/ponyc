trait tag T
  be f(p: ((None, U8) | (String, U8)))

actor A is T
  let _env: Env
  new create(env: Env) => _env = env
  be f(p: ((None | String), U8)) =>
    _env.out.print("tuple " + p._2.string())
    B(_env).start()

actor B is T
  let _env: Env
  new create(env: Env) => _env = env
  be start() =>
    let t: T = this
    t.f(("b", 6))
  be f(p: ((None, U8) | (String, U8))) =>
    match p
    | (let s: String, let n: U8) => _env.out.print(s + " " + n.string())
    else
      _env.out.print("wrong")
    end

actor Main
  new create(env: Env) =>
    let t: T = A(env)
    t.f((None, 5))
