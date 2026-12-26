actor Main
  new create(env: Env) =>
    target(where b = 1)

  fun target(a: U32 = 7, b: U32) => None

  fun through_trait(t: Target) =>
    t.target(where b = 1)

trait Target
  fun target(a: U32 = 7, b: U32)

primitive Partial
  fun apply(t: Target) =>
    let f = t~target(where b = 1)
    f()
