type Opt[X] is (X | None)
type FrozenOpt[X] is Opt[X] val

actor Main
  new create(env: Env) =>
    let a: FrozenOpt[Array[U8]] = recover val [as U8: 1; 2] end
    match a
    | let arr: Array[U8] val => env.out.print(arr.size().string())
    end
