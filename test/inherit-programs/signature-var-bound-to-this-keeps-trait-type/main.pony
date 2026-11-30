// T's swap() binds var me to this, reads me.name(), assigns another T to me
// and reads me.name() again. me can hold any T, so it keeps T's type, and the
// second call runs the new value's name(). Expects "C E" then "E C".
trait T
  fun name(): String
  fun ref swap(o: T ref): String =>
    var me = this
    let first = me.name()
    me = o
    first + " " + me.name()

class C is T
  new create() => None
  fun name(): String => "C"

class E is T
  new create() => None
  fun name(): String => "E"

actor Main
  new create(env: Env) =>
    env.out.print(C.swap(E))
    env.out.print(E.swap(C))
