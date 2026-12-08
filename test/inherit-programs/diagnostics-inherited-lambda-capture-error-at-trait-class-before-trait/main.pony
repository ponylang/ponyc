// Foo.f() binds me = this and captures me in a lambda as m: U8, which a Foo
// is not. C provides Foo and is declared before it. Expects one "right side
// must be a subtype of left side" error, at Foo, with no note naming C: the
// same result as with Foo declared first.
class C is Foo
  new create() => None
  fun g(): U8 => 7
trait Foo
  fun g(): U8 ?
  fun f(): U8 =>
    let me = this
    let h = {()(m: U8 = me, me): U8 ? => me.g()?}
    try h()? else 0 end
actor Main
  new create(env: Env) => env.out.print(C.f().string())
