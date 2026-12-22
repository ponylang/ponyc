trait tag T
  be f(p: ((E1, E1) | (E1, E2)))

actor C is T
  let _env: Env

  new create(env: Env) =>
    _env = env

  be f(p: ((E1 | C), (E1 | E2))) =>
    _env.out.print(
      match p._1
      | let e: E1 => "E1"
      | let c: C => "C"
      end)
    _env.out.print(
      match p._2
      | let e: E1 => "E1"
      | let e: E2 => "E2"
      end)

actor D is T
  be f(p: ((E1, E1) | (E1, E2))) => None

actor E1
actor E2

actor Main
  // Don't reorder these calls. In this order the compiler reaches `T.f` before
  // it reaches `C.f`'s parameter type, which is the case this program tests.
  new create(env: Env) =>
    go((C(env), E1))
    let d: T = D
    d.f((E1, E1))

  fun go(p: ((E1 | C), (E1 | E2))) =>
    match p._1
    | let c: C =>
      let t: T = c
      t.f((E1, E2))
    end
