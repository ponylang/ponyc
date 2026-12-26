// TakesNamed's method can't take these type arguments, so OnlyNamed's body
// isn't compiled with them. Each has an iso or a trn inside it.
interface val Named
  fun name(): String

trait val TakesNamed
  fun f[A: Named](): String

trait val TakesAny
  fun f[A: Any #any](): String

class val OnlyNamed is TakesNamed
  let _a: (Named | None)

  new val create(a: (Named | None)) => _a = a

  fun f[A: Named](): String =>
    match _a
    | let a: A => a.name()
    else
      "OnlyNamed"
    end

class val Both is (TakesNamed & TakesAny)
  fun f[A: Any #any](): String => "both"

class Holder[A: #any*]

type Strings is Array[String iso]

actor Main
  new create(env: Env) =>
    let only: TakesNamed = OnlyNamed(None)
    let both: (TakesNamed & TakesAny) = Both
    env.out.print(both.f[Array[String iso] val]())
    env.out.print(both.f[Holder[String iso^] val]())
    env.out.print(both.f[Array[String trn] val]())
    env.out.print(both.f[Array[Array[String iso] iso] val]())
    env.out.print(both.f[Strings val]())
    env.out.print(both.f[(Array[String iso] val | Array[U8 iso] val)]())
    env.out.print(both.f[Array[(U8 iso, U16 trn, U32 iso, U64 iso)] val]())
