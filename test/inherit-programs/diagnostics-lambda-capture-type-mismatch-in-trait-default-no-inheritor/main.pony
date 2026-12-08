// A trait default binds `me = this` and captures it in a lambda as m: U8,
// which the compiler rejects with "argument not assignable to parameter". No
// type provides the trait. The test expects that one error from the trait's
// text.
trait Foo
  fun g(): U8 ?
  fun f(): U8 =>
    let me = this
    let h = {()(m: U8 = me, me): U8 ? => me.g()?}
    try h()? else 0 end
actor Main
  new create(env: Env) => None
