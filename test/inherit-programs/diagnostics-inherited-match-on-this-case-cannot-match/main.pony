// f() is checked once, in Foo, where this may be Stringable. C is not
// Stringable, so for C the case never matches. Expects no error, and plain.
trait Foo
  fun f(): String =>
    match this
    | let s: Stringable box => s.string()
    else "plain" end
class C is Foo
  new create() => None
actor Main
  new create(env: Env) => env.out.print(C.f())
