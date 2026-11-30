// Foo's f() wraps the partial g() in a try. It is checked once, in trait Foo,
// where g() is partial, so the try is needed. C's g() is not partial. Expects
// the program to compile and print 7.
trait Foo
  fun g(): U8 ?
  fun f(): U8 => try g()? else 0 end

class C is Foo
  new create() => None
  fun g(): U8 => 7

actor Main
  new create(env: Env) =>
    env.out.print(C.f().string())
