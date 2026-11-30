// Foo.f binds s = name() and passes s to Sink twice. f is written in Foo, where
// name returns String val, so s is val even in an object literal whose name
// returns String iso^. Expects "4".
primitive Sink
  fun apply(s: String val): USize => s.size()
trait Foo
  fun name(): String val
  fun f(): USize =>
    let s = name()
    Sink(s) + Sink(s)
actor Main
  new create(env: Env) =>
    let o = object is Foo fun name(): String iso^ => "ab".clone() end
    env.out.print(o.f().string())
