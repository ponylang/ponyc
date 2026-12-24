// Whether T[A] and T[X iso^] differ only in a ^ depends on A, and so does
// whether T[(A, X iso)] and T[(A, X iso^)] do. Only the type argument
// settles that, in code generation, so the generic method compiles.
class X
trait T[A]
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
