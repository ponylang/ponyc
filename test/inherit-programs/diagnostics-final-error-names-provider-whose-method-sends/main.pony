// C1 and C2 both get _final() from Foo, which calls g(). C1 overrides g() to
// send nothing; C2 gets Foo's g(), which creates an actor. Expects one error,
// for C2, with a note naming C2.
actor Pinger
  be ping() => None

trait Foo
  fun tag g() => Pinger
  fun _final() => g()

class C1 is Foo
  new create() => None
  fun tag g() => None

class C2 is Foo
  new create() => None

actor Main
  new create(env: Env) =>
    C1
    C2
