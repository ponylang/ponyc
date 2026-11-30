// f() binds v to an iftype whose then branch returns x, and C fills A with P,
// which is not Stringable. In Foo, v's type holds A narrowed to Stringable,
// which Show[T: Stringable] accepts, and for C v is always "s". The program
// should compile and print "s", but code generation gives the narrowed A the
// type P, and Show[(P | String)] has no string() method for P (#6781).
// Expects that error, reported twice.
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
