// The call on the trait runs the default argument of a C[X iso] and of a
// C[X iso^]. Each sends a value that is traced for garbage collection. In
// C[X iso], a Box[X iso] is a val, so the trace follows its fields. In C[X
// iso^], a Box[X iso] is a tag, so the trace doesn't. So the two need their own
// code for the default argument.
class X

class Box[A: Any #any*]
  let s: String = "read"

primitive Mk[A: Any #any*]
  fun apply(): (Box[A] val | Box[A!] tag) => recover val Box[A] end

actor Sink
  be take[A: Any #send](x: A) => None

trait T
  fun f(x: None = None)

class C[A: Any #any*] is T
  new create() => None
  fun f(x: None = Sink.create().take[(Box[A] val | Box[A!] tag)](
    Mk[A]())) => None

actor Main
  new create(env: Env) =>
    let ts = [as T: C[X iso]; C[X iso^]]
    for t in ts.values() do t.f() end
