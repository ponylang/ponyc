// T's f() binds var x = get() with no declared type, then assigns None. C
// overrides get() to return only U64. In f(), get() has T's type (U64 | None),
// so x is a (U64 | None) and the assignment is allowed. Expects "ok".
trait T
  fun get(): (U64 | None)
  fun f(): String =>
    var x = get()
    x = None
    "ok"
class C is T
  new create() => None
  fun get(): U64 => 1
actor Main
  new create(env: Env) => env.out.print(C.f())
