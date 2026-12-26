// A bare lambda can have default arguments. Its bare lambda type has none, so a
// call through that type has all the arguments.

primitive P
  fun @inc(x: U32, by: U32 = 1): U32 => x + by

actor Main
  new create(env: Env) =>
    let partial: @{(U32, U32): U32} = P~inc()
    let written: @{(U32, U32): U32} = @{(x: U32, by: U32 = 2): U32 => x + by}
    env.out.print(partial(1, 2).string())
    env.out.print(written(3, 4).string())
