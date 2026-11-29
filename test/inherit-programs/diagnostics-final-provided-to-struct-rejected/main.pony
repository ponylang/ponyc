// S is a struct that gets _final() from Foo. A struct can't have a _final
// method. Expects that error, with a note naming S.
trait Foo
  fun _final() => None

struct S is Foo
  new create() => None

actor Main
  new create(env: Env) =>
    S
