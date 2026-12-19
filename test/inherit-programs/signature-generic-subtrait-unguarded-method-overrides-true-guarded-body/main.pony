// In A[U8], the guard of A's specialization is true, so the specialization is
// the unguarded f of A[U8]. B's own unguarded f overrides it, and D takes B's.
// E takes A's as A[U16]. Expects "b-general 65535".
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
