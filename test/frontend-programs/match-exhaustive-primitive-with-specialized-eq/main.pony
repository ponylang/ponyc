// The specialization of eq that P[U8] selects returns false, so the case P[U8]
// takes no value.
primitive P[A: Any val]
  fun eq(that: P[A]): Bool iftype A <: U8 => false
  fun eq(that: P[A]): Bool => this is that
  fun ne(that: P[A]): Bool => not eq(that)
class val Q

actor Main
  new create(env: Env) => f(P[U8])
  fun f(x: (P[U8] | Q)) =>
    match \exhaustive\ x
    | P[U8] => None
    | let q: Q => None
    end
