// A lambda in G[A].f captures v, of type (Get[A] & Marker), and runs an iftype
// on A. For G[P], A is not Stringable, so the lambda returns other. For G[U8]
// it is, so the lambda calls string() on v.get() and returns 5.
interface val Get[A: Any val]
  fun get(): A
interface val Marker
primitive P
class val V[A: Any val] is Get[A]
  let _v: A
  new val create(v: A) => _v = v
  fun get(): A => _v
class G[A: Any val]
  fun f(v: (Get[A] & Marker)): String =>
    let g = {()(v): String =>
      iftype A <: Stringable val then v.get().string() else "other" end } val
    g()
actor Main
  new create(env: Env) =>
    env.out.print(G[P].f(V[P](P)))
    env.out.print(G[U8].f(V[U8](5)))
