// A lambda capture without a value reads its field before a later capture
// value consumes this.
class C
  var x: U8 = 3

  fun iso f(): U8 =>
    let l = {ref()(x, a: C iso = consume this): U8 => x + a.x}
    l()

actor Main
  new create(env: Env) =>
    env.out.print((recover iso C end).f().string())
