// f()'s iftype tests the trait's A, which Baz fills with (P | None), then the
// method's own B. The A branch can't run for Baz. Expects "b" for f[U8] and
// "other" for f[P]: the elseif on B depends on f's type argument.
primitive P
trait Foo[A: Any val]
  fun mk(): A
  fun f[B: Any val](b: B): String =>
    iftype A <: Stringable val then mk().string()
    elseif B <: Stringable val then "b"
    else "other" end
class Baz is Foo[(P | None)]
  new create() => None
  fun mk(): P => P
actor Main
  new create(env: Env) => env.out.print(Baz.f[U8](1)); env.out.print(Baz.f[P](P))
