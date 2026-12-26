// C[X iso] and C[X iso^] share their code, and with it the code for the default
// argument that the call on the trait runs. In that code, nothing tells whether
// the trace of the sent value has to follow its fields.
class X

class Box[A: Any #any]
  let s: String = "read"

primitive Mk[A: Any #any]
  fun apply(): (Box[A] val | Box[A!] tag) => recover val Box[A] end

actor Sink
  be take[A: Any #send](x: A) => None

trait T
  fun f(x: None = None)

class C[A: Any #any] is T
  new create() => None
  fun f(x: None = Sink.create().take[(Box[A] val | Box[A!] tag)](
    Mk[A]())) => None

actor Main
  new create(env: Env) =>
    let ts = [as T: C[X iso]; C[X iso^]]
    for t in ts.values() do t.f() end
