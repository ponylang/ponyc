use l = "lib"

primitive T064Run
  fun apply(env: Env) =>
    let t: l.T064T[U8] val = object val is l.T064T[U8] end
    _P(env,
      "trait-literal-growing-type-arg-trait-in-other-package",
      t.m().m().m().n())

class val T167C is l.T167T[U8]
  new val create() => None
  fun get(): U8 => 1
primitive T167Run
  fun apply(env: Env) =>
    let a = T167C.m(3)
    let b = a.m(4)
    _P(env,
      "trait-literal-type-parameter-capture-from-other-package",
      a.get().string() + " " + b.get().string())
