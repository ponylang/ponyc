// Foo's f() binds var v = mk() with no declared type, then assigns None. C
// overrides mk() to return only U8. In f(), mk() has Foo's type (U8 | None), so
// v is a (U8 | None) and the assignment is allowed. Expects "ok".
trait Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    var v = mk()
    v = None
    "ok"
class C is Foo
  new create() => None
  fun mk(): U8 => 3
actor Main
  new create(env: Env) => env.out.print(C.f())
