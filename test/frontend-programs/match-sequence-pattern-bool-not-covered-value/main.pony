// A sequence whose last element is `true` covers only `true`, so this match
// isn't exhaustive and its type includes `None`.
actor Main
  new create(env: Env) =>
    let b = env.args.size() > 5
    let r: U32 = match b
    | (env.out.print("x"); true) => 1
    end
