// lib names its private _H only through the private alias _PrivH, which
// doesn't make _H accessible. Main calls name() on the result of MakeH.
// Expects the error for a lookup on another package's private type.
use l = "lib"

actor Main
  new create(env: Env) =>
    env.out.print(l.MakeH().name())
