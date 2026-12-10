use @pony_exitcode[None](code: I32)

// Generic code calls f on C[Array[T] val]. C's first guard is undecided when
// lookup types the call there, so the call takes the default method's type,
// and for T = U8 dispatch runs the first specialization.

class C[A: Any val]
  new create() => None
  fun f(): String iftype A <: Array[U8] val => "first"
  fun f(): U8 iftype A <: Any val => 2
  fun f(): (U8 | String) => 0

primitive G[T: Any val]
  fun apply(c: C[Array[T] val]): (U8 | String) =>
    c.f()

actor Main
  new create(env: Env) =>
    let ok =
      match G[U8](C[Array[U8] val])
      | let s: String => s == "first"
      else false
      end and
      match G[U16](C[Array[U16] val])
      | let n: U8 => n == 2
      else false
      end

    @pony_exitcode(if ok then 0 else 1 end)
