// f's default argument has an iftype branch that calls A.special(), which only
// a P has. Main calls f through a Foo[Q]. Bar inherits f from Foo[Q], so its
// default argument has A as Q and that branch can't run. The program must
// compile and print "other".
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
  new create(env: Env) =>
    let t: Foo[Q] = Bar
    env.out.print(t.f())
