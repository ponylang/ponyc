// The parameter of G's f is an intersection that holds the type parameter A.
// Inside iftype A <: Stringable, x.get().string() can be called. (P | None) is
// not Stringable, so f prints other; P2 and U8 are, so f prints p2 and 5.
interface val Get[A: Any val]
  fun get(): A
interface val Marker
primitive P
primitive P2
  fun string(): String iso^ => "p2".clone()

class val V[A: Any val] is Get[A]
  let _v: A
  new val create(v: A) => _v = v
  fun get(): A => _v

class G[A: Any val]
  fun f(x: (Get[A] & Marker)): String =>
    iftype A <: Stringable val then x.get().string() else "other" end

actor Main
  new create(env: Env) =>
    env.out.print(G[(P | None)].f(V[(P | None)](P)))
    env.out.print(G[P2].f(V[P2](P2)))
    env.out.print(G[U8].f(V[U8](5)))
