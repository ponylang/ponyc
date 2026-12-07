// A trait's box default method captures `s = this` in a lambda. The capture
// has the type Foo box: box is the method's receiver capability. Class C
// provides the trait, so the lambda calls C's g and the program prints 7.
trait Foo
  fun g(): U8 ?
  fun f(): U8 =>
    let h = {()(s = this): U8 ? => s.g()?}
    try h()? else 0 end
class C is Foo
  new create() => None
  fun g(): U8 => 7
actor Main
  new create(env: Env) => env.out.print(C.f().string())
