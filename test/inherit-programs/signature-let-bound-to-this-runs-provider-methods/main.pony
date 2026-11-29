// T's describe() binds me to this, and calls name() on me and on this. For
// C and D both calls run the provider's own name(). Expects "C C" then "D D".
trait T
  fun name(): String
  fun describe(): String =>
    let me = this
    me.name() + " " + this.name()

class C is T
  new create() => None
  fun name(): String => "C"

primitive D is T
  fun name(): String => "D"

actor Main
  new create(env: Env) =>
    env.out.print(C.describe())
    env.out.print(D.describe())
