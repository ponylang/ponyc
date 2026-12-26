// TakesNamed's method can't take a recursive type, so OnlyNamed's body isn't
// compiled with one.
type Tree is (U8 | Array[Tree] val)
type Left is (U8 | Array[Right] val)
type Right is (U16 | Array[Left] val)
type List[A: Any val] is (A | Array[List[A]] val)

interface val Named
  fun name(): String

trait val TakesNamed
  fun f[A: Named](a: A): String

trait val TakesAny
  fun f[A: Any val](a: A): String

class val OnlyNamed is TakesNamed
  fun f[A: Named](a: A): String => a.name()

class val Both is (TakesNamed & TakesAny)
  fun f[A: Any val](a: A): String => "both"

actor Main
  new create(env: Env) =>
    let only: TakesNamed = OnlyNamed
    let both: (TakesNamed & TakesAny) = Both
    env.out.print(both.f[Tree](U8(1)))
    env.out.print(both.f[Left](U8(1)))
    env.out.print(both.f[List[U8]](U8(1)))
    env.out.print(both.f[Array[Tree] val](recover val Array[Tree] end))
