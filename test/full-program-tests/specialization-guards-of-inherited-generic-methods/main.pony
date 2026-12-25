// The compiler takes C's method out of its group, frees the group, and then
// compares the guard with those of T's methods. The size of the signature
// matters: with this one, something else uses the memory of the group by then.

interface val Pick[Q: Any val]
  fun pick[Y: Q](y: Y): Q

class val Give[A: Any val]
  new val create() => None
  fun pick[Y: A](y: Y): Y => y

trait T
  fun f[Z: Any val](z: (None | U8 | U16 | U32), p0: U64 = 0): String =>
    "default"

  fun f[Z: Any val](z: (None | U8 | U16 | U32), p0: U64 = 0): String
    iftype Z <: Give[Z] val
  =>
    "trait 1"

  fun f[Z: Any val](z: (None | U8 | U16 | U32), p0: U64 = 0): String
    iftype Z <: Pick[Z] val
  =>
    "trait 2"

class C is T
  new create() => None

  fun f[Z: Any val](z: (None | U8 | U16 | U32), p0: U64 = 0): String
    iftype Z <: Pick[Z] val
  =>
    "local"

actor Main
  new create(env: Env) =>
    let t: T = C
    env.out.print(t.f[U8](None))
