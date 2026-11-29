// x, with the written type T box, is bound to this. Like any local bound to
// this, it holds S as a T, which a struct can't be, even though x is used
// only as a receiver. Expects the error.
trait T
  fun n(): String => "n"
  fun f(): String =>
    let x: T box = this
    x.n()

struct S is T
  new create() => None

actor Main
  new create(env: Env) => env.out.print(S.f())
