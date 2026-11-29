// P gets same() from T, which compares this with an Other. For P this is a
// P, and P and Other can never be the same object, but same() is type-checked
// only in T, where this is any T. Expects no error, and "false".
primitive Other

trait T
  fun same(x: Other): Bool => this is x

primitive P is T

actor Main
  new create(env: Env) => env.out.print(P.same(Other).string())
