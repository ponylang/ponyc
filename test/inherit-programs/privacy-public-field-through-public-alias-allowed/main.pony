// lib's public alias PubK names its private class _K, so Main can read _K's
// public field n. Expects 5.
use l = "lib"

actor Main
  new create(env: Env) =>
    let k: l.PubK = l.MakeK()
    env.out.print(k.n.string())
