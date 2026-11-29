// T's describe() has a specialization guarded by iftype A <: Stringable val,
// which calls a.string(). C1 fills A with MyVal, which is not Stringable, and
// C2 with U32. Expects "opaque" then "7": the guard fails for C1, so C1 runs
// the unguarded body, with no error.
class val MyVal
  new val create() => None

trait T[A: Any val]
  fun describe(a: A): String => "opaque"
  fun describe(a: A): String iftype A <: Stringable val => a.string()

class C1 is T[MyVal]
class C2 is T[U32]

actor Main
  new create(env: Env) =>
    env.out.print(C1.describe(MyVal))
    env.out.print(C2.describe(7))
