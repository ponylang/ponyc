// Foo's f() checks whether mk() is b. It is checked once, in Foo, where mk()
// can return a B1. C's mk() returns A1, so for C the check is always false.
// Expects the program to compile and print "diff", with no error.
class A1
  new create() => None
class B1
  new create() => None
trait Foo
  fun mk(): (A1 | B1)
  fun f(b: B1): String => if mk() is b then "same" else "diff" end
class C is Foo
  new create() => None
  fun mk(): A1 => A1
actor Main
  new create(env: Env) => env.out.print(C.f(B1))
