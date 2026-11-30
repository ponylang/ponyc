// S is a struct that gets twice() from T, which uses this as a value twice.
// Expects one error for twice(), at the first use, with a note naming S.
trait T
  fun twice(): (T box, T box) => (this, this)

struct S is T
  new create() => None

actor Main
  new create(env: Env) => S.twice()
