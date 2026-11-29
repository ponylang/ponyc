// _Auth's only constructor is private, so main can't create one through the
// public alias Auth, though it can use one that lib makes. Expects the error.
use l = "lib"

actor Main
  new create(env: Env) =>
    env.out.print(l.Lib.privileged(l.Lib.mint()))
    env.out.print(l.Lib.privileged(l.Auth._create()))
