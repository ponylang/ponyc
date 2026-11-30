// lib's MakeH returns lib's private _H, and no public alias in lib names _H.
// Main calls name() on the result. Expects the error for a lookup on another
// package's private type.
use l = "lib"

actor Main
  new create(env: Env) =>
    env.out.print(l.MakeH().name())
