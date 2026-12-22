// Each f copies a value of type (Get[A] & Marker) into a local and calls
// string() on the local's get() inside iftype A <: Stringable. G's value comes
// from a method and H's from a parameter. G[(P | None)] prints other; H[U8]
// prints 3.
interface val Get[A: Any val]
  fun get(): A
interface val Marker
primitive P
class val V[A: Any val] is Get[A]
  let _v: A
  new val create(v: A) => _v = v
  fun get(): A => _v
class G[A: Any val]
  let _p: (Get[A] & Marker)
  new create(p: (Get[A] & Marker)) => _p = p
  fun mk(): (Get[A] & Marker) => _p
  fun f(): String =>
    let v = mk()
    iftype A <: Stringable val then v.get().string() else "other" end
class H[A: Any val]
  fun f(x: (Get[A] & Marker)): String =>
    let v = x
    iftype A <: Stringable val then v.get().string() else "other" end
actor Main
  new create(env: Env) =>
    env.out.print(G[(P | None)](V[(P | None)](P)).f())
    env.out.print(H[U8].f(V[U8](3)))
