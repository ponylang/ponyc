// x, with the written type T box, is bound to this. Like any local bound to
// this, it holds S as a T, which a struct can't be, even though x is only
// compared with `is`. Expects the error.
trait T
  fun f(): Bool =>
    let x: T box = this
    x is this

struct S is T
  new create() => None

actor Main
  new create(env: Env) => env.out.print(S.f().string())
