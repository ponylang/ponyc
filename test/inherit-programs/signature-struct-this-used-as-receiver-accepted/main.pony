// In each method S takes, `this` is used only as a receiver or compared with
// `is`: directly, and through a chain whose result is called on. Expects
// "n gtrue h".
trait T
  fun n(): String => "n"
  fun h(): String => "h"
  fun f(): String => this.n()
  fun k(): String => "g" + (this is this).string()
  fun c(): String => this.>n().h()

struct S is T
  new create() => None

actor Main
  new create(env: Env) =>
    let s = S
    env.out.print(s.f() + " " + s.k() + " " + s.c())
