// Foo's f() has a default argument whose try can never error, and Main calls
// f() on Bar using that default. The error is reported once, at the default,
// and not again for the call. Expects one error.
trait Foo[A: Any val]
  fun f(s: String = try "x" else "y" end): String => s

class Bar is Foo[String]
  new create() => None

actor Main
  new create(env: Env) => env.out.print(Bar.f())
