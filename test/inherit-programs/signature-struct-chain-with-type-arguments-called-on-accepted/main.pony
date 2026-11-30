// The value of this.>q[U8]() is this, and it is used only as a receiver, so
// S can take k. Expects "h".
trait T
  fun q[X](): String => "q"
  fun h(): String => "h"
  fun k(): String => this.>q[U8]().h()

struct S is T
  new create() => None

actor Main
  new create(env: Env) => env.out.print(S.k())
