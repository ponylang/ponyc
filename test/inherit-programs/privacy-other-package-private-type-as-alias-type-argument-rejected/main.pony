// lib's public alias PubW is Wrapper[_H]: it names lib's private _H only as a
// type argument, which doesn't make _H accessible. Main calls name() on the
// _H that get() returns. Expects the error for a lookup on another package's
// private type.
use l = "lib"

actor Main
  new create(env: Env) => env.out.print(l.MakeW().get().name())
