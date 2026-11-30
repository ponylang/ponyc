// x, with the written type T box, is bound to a chain on this. Like any local
// bound to this, it holds S as a T, which a struct can't be. Expects the
// error.
trait T
  fun n(): String => "n"
  fun f(): String =>
    let x: T box = this.>n()
    x.n()

struct S is T
  new create() => None

actor Main
  new create(env: Env) => env.out.print(S.f())
