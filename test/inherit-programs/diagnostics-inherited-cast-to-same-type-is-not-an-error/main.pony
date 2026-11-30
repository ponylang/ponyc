// Foo's f() casts mk() to U8 and is checked once, in Foo, where mk() returns
// (U8 | None), so the cast is not redundant there. C's mk() returns U8.
// Expects the program to compile and print 7.
trait Foo
  fun mk(): (U8 | None)
  fun f(): U8 => try mk() as U8 else 0 end
class C is Foo
  new create() => None
  fun mk(): U8 => 7
actor Main
  new create(env: Env) => env.out.print(C.f().string())
