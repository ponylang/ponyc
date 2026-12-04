// Only the last element of a sequence in a pattern is compared, so the other
// elements don't need an eq method.
actor Main
  new create(env: Env) =>
    match U32(1)
    | (env; U32(1)) => env.out.print("matched")
    else
      env.out.print("no match")
    end
