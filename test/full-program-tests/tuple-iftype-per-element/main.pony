// A tuple satisfies an empty-interface constraint only when every element
// does. Main tag isn't #read, so (USize, Main tag) takes the else branch, and
// (USize, String val) takes the then branch.
actor Main
  new create(env: Env) =>
    env.exitcode((f[(USize, Main tag)]() * 10) + f[(USize, String val)]())

  fun f[A: Any #any](): I32 =>
    iftype A <: Any #read then 1 else 2 end
