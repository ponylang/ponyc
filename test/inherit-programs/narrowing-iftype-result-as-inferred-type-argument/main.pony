// f() binds v to an iftype whose then branch's value is x, and C fills A with
// P, which is not Stringable. Outside the branch, the then branch's x has the
// condition's type, so v is a Stringable val (a String is one), and the
// compiler infers that as the type argument of `Show(v)`. For C, v is always
// "s". Expects "s" (#6781).
primitive P
primitive Show
  fun apply[T: Stringable val](t: T): String => t.string()
trait Foo[A: Any val]
  fun f(x: A): String =>
    let v = iftype A <: Stringable val then x else "s" end
    Show(v)
class C is Foo[P]
  new create() => None
actor Main
  new create(env: Env) => env.out.print(C.f(P))
