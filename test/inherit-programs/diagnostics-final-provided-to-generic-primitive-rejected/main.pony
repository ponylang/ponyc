// P[A] is a generic primitive that gets _final() from Foo. A primitive with
// type parameters can't have a _final method. Expects that error, with a note
// naming P.
trait val Foo
  fun _final() => None

primitive P[A] is Foo

actor Main
  new create(env: Env) =>
    P[U8]
