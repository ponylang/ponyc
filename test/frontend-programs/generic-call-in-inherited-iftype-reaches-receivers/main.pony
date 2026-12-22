// K inherits g, where a is narrowed to HasName. The type argument that the call
// of f infers from it has to be Point and not an intersection with HasName, or
// the call doesn't reach f in R1 and R2, which need a concrete type argument.
interface val Make
  new val create()

interface val HasName
  fun name(): String

class val Point is HasName
  new val create() => None
  fun name(): String => "p"

trait M
  fun f[V: Make val](v: V): String

class R1 is M
  new create() => None
  fun f[V: Make val](v: V): String =>
    V.create()
    "R1"

class R2 is M
  new create() => None
  fun f[V: Make val](v: V): String =>
    V.create()
    "R2"

trait T[A: Make val, B: Make val]
  fun g(m: M, a: A): String =>
    iftype A <: HasName then m.f(a) else "else" end

class K[Y: Make val] is T[Y, Y]
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print(K[Point].g(R1, Point))
    env.out.print(K[Point].g(R2, Point))
