// A tuple is a subtype of `Any` only when each of its elements is.
class \nosupertype\ N

primitive Check[A]
  fun apply(): String =>
    iftype A <: Any #any then "subtype of Any" else "not a subtype of Any" end

actor Main
  new create(env: Env) =>
    env.out.print("(N, N): " + Check[(N, N)]())
    env.out.print("(U32, U32): " + Check[(U32, U32)]())
