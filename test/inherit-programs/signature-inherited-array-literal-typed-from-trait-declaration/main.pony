// Foo's f() builds an array from mk() with no declared type and pushes None.
// C overrides mk() to return only U8. In f(), mk() has Foo's type
// (U8 | None), so the array holds (U8 | None) and the push is allowed. Expects
// 2.
trait Foo
  fun mk(): (U8 | None)
  fun f(): USize =>
    let a = [mk()]
    a.push(None)
    a.size()
class C is Foo
  new create() => None
  fun mk(): U8 => 3
actor Main
  new create(env: Env) => env.out.print(C.f().string())
