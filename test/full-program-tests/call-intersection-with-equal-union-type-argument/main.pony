// When X, Y and Z are known, (Y | Z) is one type written in two ways, so it can
// be the type argument for a method that makes one.
primitive P1
primitive P2

class val W[Z: Any val]
  new val create() => None

trait M[X: Any val]
  fun val g[A: X](x: U8): String

trait N[X: Any val]
  fun ref g[A: X](x: (U8 | None)): (String | None)

class C is (M[W[(P1 | P2)]] & N[W[(P1 | P2)]])
  new create() => None
  fun box g[A: W[(P1 | P2)]](x: (U8 | None)): String =>
    A.create()
    match x | None => "none" | let n: U8 => n.string() end

actor Main
  new create(env: Env) =>
    env.out.print(f[W[(P1 | P2)], W[(P1 | P2)], W[(P2 | P1)]](C))
    env.out.print(g[W[(P1 | P2)], W[(P1 | P2)], W[(P2 | P1)]](C))
    env.out.print(f[W[(P1 | P2)], W[(P1 | P2)], W[(P1 | P2)]](C))

  fun f[X: Any val, Y: X, Z: X](m: (M[X] ref & N[X] ref)): String =>
    m.g[(Y | Z)](None).string()

  fun g[X: Any val, Y: X, Z: X](m: (N[X] ref & M[X] ref)): String =>
    m.g[(Y | Z)](None).string()
