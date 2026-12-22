trait T
  fun f(p: ((None, U8) | (String, U8))): String

class val C is T
  fun f(p: ((C val | None | String), U8)): String => "tuple " + p._2.string()

class val D is T
  fun f(p: ((None, U8) | (String, U8))): String => "D"

actor Main
  // Don't reorder these calls. In this order the compiler reaches `T.f` before
  // it reaches the type of `C.f`'s parameter, which is the case this program
  // tests.
  new create(env: Env) =>
    go(env, (C, 7))
    let d: T val = D
    d.f((None, 1))

  fun go(env: Env, p: ((C val | None | String), U8)) =>
    match p._1
    | let c: C val =>
      let t: T val = c
      env.out.print(t.f((None, 5)))
    end
