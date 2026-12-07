// Outside the branch, a narrowing on the right of an arrow and in the second
// element of a tuple subject takes the condition's type. An iftype bound to a
// declared type that doesn't name the parameter is checked one branch at a
// time. Expects "s", "qux", "qux" and "foo".
trait val Bar
  fun bar(): String

trait val Qux
  fun qux(): String

trait val Foo
  fun foo(): String

class val Baz is (Bar & Qux & Foo)
  new val create() => None
  fun bar(): String => "bar"
  fun qux(): String => "qux"
  fun foo(): String => "foo"

class Holder[A: Any #read]
  let _a: A
  new create(a: A) => _a = a
  fun f(): String =>
    let w = iftype A <: Stringable #read then _a else "x" end
    w.string()

primitive P
  fun t[A: Any val, B: Any val](a: A, b: B): String =>
    let w = iftype (A, B) <: (Bar, Qux) then b else Baz end
    w.qux()

  fun c[A: Foo val](a: A, b: Foo val): String =>
    let x: Foo val = iftype A <: Bar val then a else b end
    x.foo()

actor Main
  new create(env: Env) =>
    env.out.print(Holder[String box]("s").f())
    env.out.print(P.t[Baz, Baz](Baz, Baz))
    env.out.print(P.t[U8, Baz](1, Baz))
    env.out.print(P.c[Baz](Baz, Baz))
