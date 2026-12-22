// A default argument holds an iftype on the class type parameter.
// Bar[Q] must get other and Bar[P] must get 255.
interface val Make
  new val create()

primitive P
  new create() => None
  new special() => None
  fun text(): String => "255"

primitive Q

class Bar[A: Make]
  new create() => None
  fun f(s: String = iftype A <: P then A.special().text() else "other" end): String => s
actor Main
  new create(env: Env) => env.out.print(Bar[Q].f()); env.out.print(Bar[P].f())
