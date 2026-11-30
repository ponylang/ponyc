// T's me() returns `this` as a T, but the struct S that is provided me() is
// not a T. Expects an error at that use of `this`, naming S.
trait T
  fun name(): String => "t"
  fun me(): T box => this

struct S is T
  new create() => None

actor Main
  new create(env: Env) => env.out.print(S.me().name())
