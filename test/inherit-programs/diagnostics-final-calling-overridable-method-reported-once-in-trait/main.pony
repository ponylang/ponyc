// Foo's _final() calls g(), which a class that gets _final() from Foo can
// override. C1 overrides g() to send nothing; C2 gets Foo's g(), which creates
// an actor. Expects one error, in Foo, whatever its providers do.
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
