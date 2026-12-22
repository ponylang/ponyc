// f()'s default argument uses iftype A <: P to call A.special(), and Bar
// fills A with Q, so that branch can't run. Expects "other": Q having no
// special() is not an error in the default argument's branch.
interface val Make
  new val create()

primitive P
  new create() => None
  new special() => None
  fun text(): String => "255"

primitive Q

trait Foo[A: Make]
  fun f(s: String = iftype A <: P then A.special().text() else "other" end): String => s
class Bar is Foo[Q]
  new create() => None
actor Main
  new create(env: Env) => env.out.print(Bar.f())
