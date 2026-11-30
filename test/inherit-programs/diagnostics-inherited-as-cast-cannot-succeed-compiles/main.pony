// f() is checked once, in Foo, where mk() can return a String, so the cast is
// no error. C's mk() returns U8, so for C the cast fails; expects notstr.
trait Foo
  fun mk(): (U8 | String)
  fun f(): String =>
    try (mk() as String) else "notstr" end
class C is Foo
  new create() => None
  fun mk(): U8 => 3
actor Main
  new create(env: Env) => env.out.print(C.f())
