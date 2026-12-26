// TakesNamed has type arguments with more iso types than `ponyc` tries with and
// without a `^`, or with a recursive alias. They don't matter for whether its
// method can take a U8.
interface val Named
  fun name(): String

trait val TakesNamed[X]
  fun f[A: Named](a: A): String

trait val TakesAny
  fun f[A: Any #any](a: A): String

class val OnlyNamed[X] is TakesNamed[X]
  fun f[A: Named](a: A): String => a.name()

class val Both[X] is (TakesNamed[X] & TakesAny)
  fun f[A: Any #any](a: A): String => "both"

type Five is Array[(U8 iso, U16 iso, U32 iso, U64 iso, I8 iso)]
type Tree is (U8 | Array[Tree] iso)

primitive Dog
  fun name(): String => "dog"

primitive Calls[X]
  fun apply(env: Env) =>
    let only: TakesNamed[X] = OnlyNamed[X]
    let both: (TakesNamed[X] & TakesAny) = Both[X]
    env.out.print(only.f[Dog](Dog))
    env.out.print(both.f[U8](1))

actor Main
  new create(env: Env) =>
    Calls[Five val](env)
    Calls[Array[Tree] val](env)
