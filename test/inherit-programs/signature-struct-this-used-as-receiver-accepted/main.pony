// In each method S takes, `this` is used only as a receiver or compared with
// `is`: directly, through a chain whose result is called on, and as the last
// expression of a sequence. Expects "n gtrue h" twice.
trait T
  fun n(): String => "n"
  fun h(): String => "h"
  fun f(): String => this.n()
  fun k(): String => "g" + (this is this).string()
  fun c(): String => this.>n().h()
  fun sf(): String => (h(); this).n()
  fun sk(): String => "g" + ((h(); this) is (this)).string()
  fun sc(): String => (n(); (h(); this)).>n().h()

struct S is T
  new create() => None

actor Main
  new create(env: Env) =>
    let s = S
    env.out.print(s.f() + " " + s.k() + " " + s.c())
    env.out.print(s.sf() + " " + s.sk() + " " + s.sc())
