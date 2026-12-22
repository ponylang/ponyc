// NeedsConcrete's f needs a concrete type argument, and Takes[Make val]'s f
// doesn't, so NeedsConcrete isn't a Takes[Make val]. A match and an iftype must
// not take the branch for it. AnyArgument's f takes any type argument, so the
// same branches run for it. Expects "other", "other", "takes" and "takes".
interface val Make
  new val create()

interface val Takes[X: Any val]
  fun f[A: X](): String

class val NeedsConcrete
  new val create() => None
  fun f[A: Make val](): String =>
    A.create()
    "needs concrete"

class val AnyArgument
  new val create() => None
  fun f[A: Any val](): String => "any argument"

primitive Check
  fun by_match(a: Any val): String =>
    match a
    | let t: Takes[Make val] => "takes"
    else
      "other"
    end

  fun by_iftype[A: Any val](): String =>
    iftype A <: Takes[Make val] then "takes" else "other" end

actor Main
  new create(env: Env) =>
    env.out.print(Check.by_match(NeedsConcrete))
    env.out.print(Check.by_iftype[NeedsConcrete]())
    env.out.print(Check.by_match(AnyArgument))
    env.out.print(Check.by_iftype[AnyArgument]())
