// Foo's f() binds var v = mk() with no declared type, then assigns mk3() to
// it. C overrides mk() to return only P and mk3() to return only None. In f(),
// both calls have Foo's type (P | None), so the assignment is allowed. At
// runtime C's mk3() runs and v is None. Expects "none".
primitive P
trait Foo
  fun mk(): (P | None)
  fun mk3(): (P | None)
  fun f(): String =>
    var v = mk()
    v = mk3()
    if v is None then "none" else "p" end
class C is Foo
  new create() => None
  fun mk(): P => P
  fun mk3(): None => None
actor Main
  new create(env: Env) => env.out.print(C.f())
