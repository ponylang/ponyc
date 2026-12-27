use @pony_exitcode[None](code: I32)

interface val S
  fun s(): U8

class val D is S
  fun s(): U8 => 0

class val E is S
  fun s(): U8 => 0

// In a class that provides one of these with U8 for B, the first guard is the
// same without its last clause. It doesn't cover the second one: the type
// arguments below only satisfy the second one.
trait Chain[B: Any val]
  fun f[X, Y: X, Z: Y](): U8 => 0
  fun f[X, Y: X, Z: Y](): U8 iftype Y <: D and B <: U8 => 1
  fun f[X, Y: X, Z: Y](): U8 iftype X <: Z => 2

trait Pair[B: Any val]
  fun f[X, Y: X](): U8 => 0
  fun f[X, Y: X](): U8 iftype X <: D and B <: U8 => 1
  fun f[X, Y: X](): U8 iftype X <: Y => 2

trait Both[B: Any val]
  fun f[X, Y, Z: Y](): U8 => 0
  fun f[X, Y, Z: Y](): U8 iftype Y <: D and B <: U8 => 1
  fun f[X, Y, Z: Y](): U8 iftype Y <: X and X <: Z => 2

trait Other[B: Any val]
  fun f[X: Any val, Y: X, Z: Any val](): U8 => 0
  fun f[X: Any val, Y: X, Z: Any val](): U8 iftype X <: Z and B <: U8 => 1
  fun f[X: Any val, Y: X, Z: Any val](): U8 iftype Z <: D and Y <: S => 2

primitive ChainU8 is Chain[U8]
primitive PairU8 is Pair[U8]
primitive BothU8 is Both[U8]
primitive OtherU8 is Other[U8]

actor Main
  new create(env: Env) =>
    var failed: I32 = 0
    if ChainU8.f[E, E, E]() != 2 then failed = failed + 1 end
    if PairU8.f[E, E]() != 2 then failed = failed + 2 end
    if BothU8.f[E, E, E]() != 2 then failed = failed + 4 end
    if OtherU8.f[E, E, D]() != 2 then failed = failed + 8 end

    // The first specialization runs when its guard holds.
    if ChainU8.f[D, D, D]() != 1 then failed = failed + 16 end
    if PairU8.f[D, D]() != 1 then failed = failed + 32 end
    @pony_exitcode(failed)
