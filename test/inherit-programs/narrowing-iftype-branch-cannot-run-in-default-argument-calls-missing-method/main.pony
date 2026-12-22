// f()'s default argument calls A.name() in a branch that runs only when A is
// P. Bar fills A with Q, which has no name(), so that branch can't run for a
// call on Bar, directly or through a Foo[Q]. Expects "other" twice and no
// error.
interface val Make
  new val create()

primitive P
  fun name(): String => "P"

primitive Q

trait Foo[A: Make]
  fun f(s: String = iftype A <: P then A.name() else "other" end): String => s

class Bar is Foo[Q]
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print(Bar.f())
    let t: Foo[Q] = Bar
    env.out.print(t.f())
