// The iftype branch in Foo's _final() calls mk() on this and string() on what
// it returns. C fills A with P, which is not Stringable, so the branch can't run
// in C. Expects the _final error anyway: Foo's _final() is checked in Foo.
primitive P
trait Foo[A: Any val]
  fun tag mk(): A
  fun _final() =>
    iftype A <: Stringable val then
      let s: String = mk().string()
    end
class C is Foo[P]
  new create() => None
  fun tag mk(): P => P
actor Main
  new create(env: Env) =>
    C
    env.out.print("ok")
