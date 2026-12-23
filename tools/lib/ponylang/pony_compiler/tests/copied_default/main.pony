actor Main
  new create(env: Env) =>
    target(where b = 1)

  fun target(a: U32 = 7, b: U32) => None
