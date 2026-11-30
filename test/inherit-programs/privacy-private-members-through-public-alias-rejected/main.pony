// lib's public alias PubK names its private class _K, so Main can use _K's
// public members. _K's private method and private field stay private.
// Expects an error for each.
use l = "lib"

actor Main
  new create(env: Env) =>
    let k: l.PubK = l.MakeK()
    env.out.print(k._secret().string())
    env.out.print(k._m.string())
