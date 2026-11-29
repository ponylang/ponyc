// In Foo, x is (A | U8) and A need not be Stringable, so the Stringable case
// doesn't cover x and the else must stay. Baz gives P; expects other, then 3.
primitive P
trait Foo[A: Any val]
  fun mk(): A
  fun f(x: (A | U8)): String =>
    match x
    | let s: Stringable val => s.string()
    else
      "other"
    end
class Baz is Foo[P]
  new create() => None
  fun mk(): P => P
actor Main
  new create(env: Env) => env.out.print(Baz.f(P)); env.out.print(Baz.f(3))
