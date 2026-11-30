// B overrides A's unguarded f, and D takes A's guarded f through B as A[U8].
// E takes it as A[U16]. Expects "255 65535".
trait A[T: (Unsigned val & Integer[T] val)]
  fun f(): String => "general"
  fun f(): String iftype T <: Unsigned val => T.max_value().string()

trait B is A[U8]
  fun f(): String => "b-general"

class D is B
class E is A[U16]

actor Main
  new create(env: Env) =>
    env.out.print(D.f() + " " + E.f())
