// A sequence whose last element is `true` or `false` covers only that value,
// so these two cases together make each match exhaustive.
primitive PickInTuple
  fun apply(env: Env, b: Bool): U32 =>
    match \exhaustive\ (b, U32(1))
    | (env.out.print("tuple: true case"); true, let x: U32) => x
    | (env.out.print("tuple: false case"); false, let x: U32) => x + 1
    end

primitive Pick
  fun apply(env: Env, b: Bool): U32 =>
    match \exhaustive\ b
    | (env.out.print("plain: true case"); true) => 1
    | (env.out.print("plain: false case"); false) => 2
    end

actor Main
  new create(env: Env) =>
    env.out.print(PickInTuple(env, true).string())
    env.out.print(PickInTuple(env, false).string())
    env.out.print(Pick(env, true).string())
    env.out.print(Pick(env, false).string())
