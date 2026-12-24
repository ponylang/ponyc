// The check of Grow1 against Grow2 has no answer, because their type arguments
// get larger at each step. An array that is ref is never a subtype of one that
// is val and the reverse, so the first guard can't shadow the second.

interface val Grow1[A]
  fun f(): Grow1[Array[A]]

interface val Grow2[A]
  fun f(): Grow2[Array[A]]

primitive P[A: Any #any]
  fun f(): U8 => 1
  fun f(): U8 iftype A <: Array[Grow1[U8]] ref => 2
  fun f(): U8 iftype A <: Array[Grow2[U8]] val => 3

// Here the capability of the inner arrays decides.
primitive Q[A: Any #any]
  fun f(): U8 => 4
  fun f(): U8 iftype A <: Array[Array[Grow1[U8]] val] val => 5
  fun f(): U8 iftype A <: Array[Array[Grow2[U8]] box] val => 6

actor Main
  new create(env: Env) =>
    env.out.print(P[U8].f().string())
    env.out.print(P[Array[Grow1[U8]] ref].f().string())
    env.out.print(P[Array[Grow2[U8]] val].f().string())
    env.out.print(Q[U8].f().string())
    env.out.print(Q[Array[Array[Grow1[U8]] val] val].f().string())
    env.out.print(Q[Array[Array[Grow2[U8]] box] val].f().string())
