// A T[X iso] is never a T[X iso^], and a T[(A, X iso)] is never a
// T[(A, X iso^)], whatever A is. The compiler rejects such a pattern in code
// that isn't generic, because it doesn't tell the two apart in a match
// (ponylang/ponyc#8005). Here that depends on A, so the generic methods
// compile, and no object reaches the pattern.
class X
trait T[A: #any*]
class K[A] is T[A]

primitive P
  fun f[A](x: (T[A] | None)): String =>
    match x
    | let t: T[X iso^] => "T"
    else
      "else"
    end

  fun g[A](x: (T[(A, X iso)] | None)): String =>
    match x
    | let t: T[(A, X iso^)] => "T"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[X ref](K[X ref]))
    env.out.print(P.f[X iso](K[X iso]))
    env.out.print(P.g[U8](K[(U8, X iso)]))
