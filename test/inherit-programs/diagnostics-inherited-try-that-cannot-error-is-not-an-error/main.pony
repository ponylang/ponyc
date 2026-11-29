// Foo's f() wraps the partial mk() in a try. It is checked once, in Foo, where
// mk() is partial, so the try is needed. C's mk() is not partial. Expects the
// program to compile and print 3.
trait Foo
  fun mk(): U8 ?
  fun f(): U8 => try mk()? else 0 end
class C is Foo
  fun mk(): U8 => 3
actor Main
  new create(env: Env) =>
    let o = C
    env.out.print(o.f().string())
