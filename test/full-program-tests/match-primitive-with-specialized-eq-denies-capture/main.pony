// The eq of P[U8] is the specialization, which returns false, so a P[U8] goes
// past the first case. The second one could take it, so it can't be left out.
class C
primitive Q
primitive P[A: Any val]
  fun eq(that: P[A]): Bool iftype A <: U8 => false
  fun eq(that: P[A]): Bool => this is that
  fun ne(that: P[A]): Bool => not eq(that)

primitive F
  fun f[A](x: (A | P[U8] | Q)): String =>
    match x
    | P[U8] => "value"
    | let c: (C ref | P[U8]) => "C ref or P"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(F.f[U8](P[U8]))
    env.out.print(F.f[C val](P[U8]))
