// Comparing Grow[U8] with Loop leads to larger types at each step, so the
// iftype condition has no answer. The error is at the condition.
class Wrap[A]

class Grow[A]
  fun next(): Grow[Wrap[A]] => Grow[Wrap[A]]

interface Loop
  fun next(): Loop

primitive P
  fun f[A](): String =>
    iftype A <: Loop then
      "loop"
    else
      "something else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[Grow[U8]]())
