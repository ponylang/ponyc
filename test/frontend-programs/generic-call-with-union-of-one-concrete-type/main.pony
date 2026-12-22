// Same is one type, but a union of two ways to write it. Methods that call a
// constructor on their type parameter have to get the type and not the union.
interface val Make
  new val create()

primitive P1
primitive P2

class val W[Z: Any val] is Make
  new val create() => None

type Two[X: Any val, Y: Any val] is (X | Y)
type Same is Two[W[(P1 | P2)], W[(P2 | P1)]]

trait M[X: Any val]
  fun g[A: X](): String

class C is M[W[(P1 | P2)]]
  new create() => None
  fun g[A: W[(P1 | P2)]](): String =>
    A.create()
    "C"

class D is M[W[(P1 | P2)]]
  new create() => None
  fun g[A: W[(P1 | P2)]](): String =>
    (A).create()
    let make = (A)~create()
    make()
    "D"

trait N
  fun g[A: Make val](): String

class OnlyN is N
  new create() => None
  fun g[A: Make val](): String =>
    A.create()
    "OnlyN"

class Both is (M[Make val] & N)
  new create() => None
  fun g[A: Any val](): String => "Both"

actor Main
  new create(env: Env) =>
    let m: M[W[(P1 | P2)]] = C
    env.out.print(m.g[Same]())
    env.out.print(params[W[(P1 | P2)], W[(P1 | P2)], W[(P2 | P1)]](C))
    env.out.print(params[W[(P1 | P2)], W[(P1 | P2)], W[(P2 | P1)]](D))
    env.out.print(narrowed[Same](C))
    env.out.print(narrowed[Same](D))

    // The call on the intersection also gives OnlyN's g the type argument.
    let n: N = OnlyN
    env.out.print(n.g[W[P1]]())
    let both: (M[Make val] & N) = Both
    env.out.print(both.g[Same]())

  fun params[X: Any val, Y: X, Z: X](m: M[X]): String =>
    m.g[(Y | Z)]()

  fun narrowed[T: Any val](m: M[W[(P1 | P2)]]): String =>
    iftype T <: Same then m.g[T]() else "not narrowed" end
