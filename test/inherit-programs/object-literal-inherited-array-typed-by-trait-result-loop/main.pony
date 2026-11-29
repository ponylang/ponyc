// Foo.f builds [mk()], pushes None and loops over the array. f is written in
// Foo, where mk returns (U8 | None), so the array holds (U8 | None) even in an
// object literal whose mk returns U8. Expects "3,none,".
trait Foo
  fun mk(): (U8 | None)
  fun f(): String =>
    let a = [mk()]
    a.push(None)
    var s = String
    for e in a.values() do
      s.append(match e | let u: U8 => u.string() | None => "none" end)
      s.append(",")
    end
    s.clone()
actor Main
  new create(env: Env) =>
    let o = object is Foo fun mk(): U8 => 3 end
    env.out.print(o.f())
