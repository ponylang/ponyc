// Outside the branch, the then branch's x has the condition's type, so v is a
// Stringable val (a String is one), and the compiler infers that as the type
// argument of `Show(v)`. For Foo[P], v is always "s". Expects "s" (#6781).
primitive P
primitive Show
  fun apply[T: Stringable val](t: T): String => t.string()
class Foo[A: Any val]
  new create() => None
  fun f(x: A): String =>
    let v = iftype A <: Stringable val then x else "s" end
    Show(v)
actor Main
  new create(env: Env) => env.out.print(Foo[P].f(P))
