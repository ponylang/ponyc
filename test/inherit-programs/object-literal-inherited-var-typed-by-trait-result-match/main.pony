// Foo.f binds var v = mk(), matches on v, assigns None to v and matches again.
// f is written in Foo, where mk returns (U8 | None), so v is (U8 | None) even
// in an object literal whose mk returns U8. Expects "3/none".
trait Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    var v = mk()
    let s1 = match v | let u: U8 => u.string() | None => "none" end
    v = None
    let s2 = match v | let u: U8 => u.string() | None => "none" end
    s1 + "/" + s2
actor Main
  new create(env: Env) =>
    let o = object is Foo fun mk(): U8 => 3 end
    env.out.print(o.f())
