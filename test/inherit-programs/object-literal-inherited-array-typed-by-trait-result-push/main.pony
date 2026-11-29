// Foo.f builds [mk()] and pushes None. f is written in Foo, where mk returns
// (U8 | None), so the array holds (U8 | None) even in an object literal whose
// mk returns U8. Expects "2".
trait Foo
  fun mk(): (U8 | None)
  fun f(): USize =>
    let a = [mk()]
    a.push(None)
    a.size()
actor Main
  new create(env: Env) =>
    let o = object is Foo fun mk(): U8 => 3 end
    env.out.print(o.f().string())
