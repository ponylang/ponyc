// x is bound to this and y to x. A local bound to this holds S as a T, which
// a struct can't be, even though y is used only as a receiver. Expects the
// error.
trait T
  fun n(): String => "n"
  fun f(): String =>
    let x = this
    let y = x
    y.n()

struct S is T
  new create() => None
  fun n(): String => "s"

actor Main
  new create(env: Env) => env.out.print(S.f())
