// me is bound to `this.>q[U8]()`, whose value is `this`, and has Foo's type,
// so me.g() is a call through a trait, which might send. Expects the error.
actor Pinger
  be ping() => None

trait Foo
  fun tag g() => Pinger
  fun tag q[X]() => None
  fun _final() =>
    let me = this.>q[U8]()
    me.g()

class C is Foo
  new create() => None
  fun tag g() => None

actor Main
  new create(env: Env) =>
    C
    env.out.print("ok")
