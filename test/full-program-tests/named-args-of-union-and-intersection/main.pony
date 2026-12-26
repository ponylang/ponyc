// The members order or name their parameters in different ways. A name has to
// give its argument to the parameter with that name in the object's method.
interface val Named
  fun apply(name: String, size: U8): String
interface val Tagged
  fun apply(name: String, size: (U8 | None)): String
  fun kind(): String
interface val Sized
  fun ref apply(size: U8, name: String): String
  fun other()

class val Both
  fun apply(name: (String | U8), size: (U8 | None | String)): String =>
    name.string() + ":" + size.string()
  fun kind(): String => "both"
  fun other() => None

actor Main
  new create(env: Env) =>
    let a: (Named & Tagged & Sized) = Both
    let b: (Sized & Tagged & Named) = Both
    env.out.print(a(where size = 7, name = "a"))
    env.out.print(b(where size = 8, name = "b"))
    env.out.print(b(where name = "c", size = None))
    env.out.print(c[(Named & Tagged)](Both))
    env.out.print(d(Both))

  fun c[X: (Tagged & Named)](x: X): String => x(where size = 9, name = "d")
  fun d(x: (Named | Tagged)): String => x(where size = 10, name = "e")
