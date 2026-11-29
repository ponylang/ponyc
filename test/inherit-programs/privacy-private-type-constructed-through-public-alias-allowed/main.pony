// lib's public alias Auth names its private primitive _Auth, so main can call
// _Auth's public constructor through it. Expects "privileged action done".
use l = "lib"

actor Main
  new create(env: Env) =>
    env.out.print(l.Lib.privileged(l.Auth))
