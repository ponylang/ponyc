// An Array[U8] isn't a Maker of a String, whatever `this` is. So
// OnlyNeedsMaker's body isn't compiled with one.
interface Maker[A]
  fun make(): A^

trait NeedsMaker
  fun f[B: Maker[this->String ref] ref](b: B): String

trait TakesAny
  fun f[B: Any ref](b: B): String

class OnlyNeedsMaker is NeedsMaker
  fun f[B: Maker[this->String ref] ref](b: B): String =>
    b.make()
    "OnlyNeedsMaker"

class Both is (NeedsMaker & TakesAny)
  fun f[B: Any ref](b: B): String => "both"

actor Main
  new create(env: Env) =>
    let only: NeedsMaker = OnlyNeedsMaker
    let both: (NeedsMaker & TakesAny) = Both
    env.out.print(both.f[Array[U8] ref](Array[U8]))
