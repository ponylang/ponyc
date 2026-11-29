// Foo's f() checks whether mk() is None. It is checked once, in Foo, where
// mk() can return None. C's mk() returns only U8, so for C the check is false.
// Expects the program to compile and print "some", with no error.
trait Foo
  fun mk(): (U8 | None)
  fun f(): String => if mk() is None then "none" else "some" end
class C is Foo
  new create() => None
  fun mk(): U8 => 3
actor Main
  new create(env: Env) => env.out.print(C.f())
