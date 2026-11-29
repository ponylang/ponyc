// T's me() returns this.>touch(), and a chain's value is its receiver, so it
// returns `this` as a T. S is a struct, which is not a T. Expects an error at
// that `this`, naming S.
trait T
  fun name(): String => "t"
  fun touch() => None
  fun me(): T box => this.>touch()

struct S is T
  new create() => None

actor Main
  new create(env: Env) => env.out.print(S.me().name())
