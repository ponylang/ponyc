// A sequence whose last element is `true` covers only `true`, so a match with
// no case for `false` isn't exhaustive.
actor Main
  new create(env: Env) =>
    match \exhaustive\ (false, U32(1))
    | (true; true, let x: U32) => env.out.print("matched")
    end

    match \exhaustive\ env.args.size() > 5
    | (env.out.print("x"); true) => env.out.print("matched")
    end
