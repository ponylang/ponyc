// Foo[A].f binds v to iftype A <: Stringable val then x else "s" end and
// assigns v to a Stringable val. In the trait, x in the then branch is
// Stringable, so v is Stringable and the assignment is allowed, as in a generic
// class. C fills A with P, which is not Stringable, so only the else branch
// runs. Expects s.
primitive P
trait Foo[A: Any val]
  fun f(x: A): String =>
    let v = iftype A <: Stringable val then x else "s" end
    let w: Stringable val = v
    w.string()
class C is Foo[P]
  new create() => None
actor Main
  new create(env: Env) => env.out.print(C.f(P))
