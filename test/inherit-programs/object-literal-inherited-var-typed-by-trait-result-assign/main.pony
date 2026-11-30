// Foo.f binds var v = mk() and assigns None to it. f is written in Foo, where
// mk returns (U8 | None), so v is (U8 | None) even in an object literal whose
// mk returns U8. Expects "ok".
trait Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    var v = mk()
    v = None
    "ok"
actor Main
  new create(env: Env) =>
    let o = object is Foo fun mk(): U8 => 3 end
    env.out.print(o.f())
